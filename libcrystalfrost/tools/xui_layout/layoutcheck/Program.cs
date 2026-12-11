// layoutcheck - builds a generated XUI layout with the C# layout runtime (libcrystalfrost/unity/Runtime/UI) and compares
// every view (name, class, rect, visibility, follows) with llui's xui_dump of the same file (cftest). Part of
// libcrystalfrost (LGPL 2.1). Normally run through ../xui_check.py, which makes the dumps first.
//
// Usage: layoutcheck --file <xui file> --dumps <dir> [--resize W H] [--min W H] [--no-class] [--max N]
//                    [--insert <panel file> <tab container> <insert_at>]
//   --insert: a panel built in code and added to one of the floater's tab containers, as a postBuild does.
//                    [--panel <panel name> <panel file>]
//   --panel: a floater's empty panel built from another XUI file chosen in code (its factory map panel with
//   setXMLFilename: LLPreviewLSL's "script panel" from panel_script_ed.xml), as XuiPanelReference.WithPanelFile does.
//   <dir> holds construct.json (as built), layout.json (after the first frames), large.json (resized to W x H) and
//   min.json (resized to the minimum W x H); whichever exist are checked.
// Metrics are llui's own (label / text widths, font line heights, text line layouts) read from the dumps, so the
// check compares the layout logic, not the fonts.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using CrystalFrost.Runtime.UI.Layout;
using CrystalFrost.Runtime.UI.Xui;

class Metrics : IUiMetrics, IFontMetrics, ITextLayout
{
    readonly Dictionary<(string, string), int> widthByTextFont = new();
    readonly Dictionary<string, int> widthByText = new();
    readonly Dictionary<string, int> lineHeights = new();
    readonly Dictionary<(string, string), List<List<LLTextLine>>> layouts = new();
    public readonly HashSet<string> Missing = new();

    public void Load(JsonElement root)
    {
        if (root.TryGetProperty("fonts", out JsonElement fonts) && fonts.ValueKind == JsonValueKind.Object)
        {
            foreach (var f in fonts.EnumerateObject())
            {
                lineHeights[f.Name] = f.Value.GetInt32();
            }
        }
        // the strings widgets measure in code (cf_ui_bridge.cpp writeXuiDump: "0", ".", "-", " ")
        if (root.TryGetProperty("widths", out JsonElement widths) && widths.ValueKind == JsonValueKind.Object)
        {
            foreach (var f in widths.EnumerateObject())
            {
                foreach (var t in f.Value.EnumerateObject())
                {
                    widthByTextFont[(t.Name, f.Name)] = t.Value.GetInt32();
                }
            }
        }
        Walk(root);
    }

    void Walk(JsonElement n)
    {
        string fn = n.TryGetProperty("fn", out var f) ? f.GetString() : "";
        if (n.TryGetProperty("lh", out var lh) && fn != "")
        {
            lineHeights[fn] = lh.GetInt32();
        }
        string text = null;
        if (n.TryGetProperty("l", out var l)) text = l.GetString();
        if (n.TryGetProperty("tx", out var tx)) text = tx.GetString();
        if (text != null && n.TryGetProperty("lw", out var lw))
        {
            widthByTextFont[(text, fn)] = lw.GetInt32();
            widthByText.TryAdd(text, lw.GetInt32());
        }
        if (text != null && n.TryGetProperty("ln", out var ln))
        {
            var lines = new List<LLTextLine>();
            foreach (var r in ln.EnumerateArray())
            {
                int left = r[0].GetInt32(), top = r[1].GetInt32(), right = r[2].GetInt32(), bottom = r[3].GetInt32();
                lines.Add(new LLTextLine { Width = right - left, Height = top - bottom, Start = r[4].GetInt32(), End = r[5].GetInt32() });
            }
            if (!layouts.TryGetValue((text, fn), out var list))
            {
                layouts[(text, fn)] = list = new List<List<LLTextLine>>();
            }
            if (!list.Any(x => x.Count == lines.Count && x.Zip(lines).All(p => p.First.Width == p.Second.Width && p.First.Height == p.Second.Height)))
            {
                list.Add(lines);
            }
        }
        if (n.TryGetProperty("c", out var cs))
        {
            foreach (var c in cs.EnumerateArray()) Walk(c);
        }
    }

    static string NormFont(string font) => font switch { "EmojiSmall" => "EmojiSmall", _ => font };

    public int Width(string text, string font)
    {
        text ??= "";
        if (text.Length == 0) return 0;
        if (widthByTextFont.TryGetValue((text, NormFont(font)), out int w)) return w;
        if (widthByText.TryGetValue(text, out w)) return w;
        Missing.Add($"width '{text}' ({font})");
        return text.Length * 6;
    }

    // LLUIImage::getWidth / getHeight: the skin texture's own size (textures.xml's file in the firestorm skin, else
    // default), read from the image file's header; 16 x 16 for an unknown image or format.
    readonly Dictionary<string, (int, int)> imageSizes = new();
    public (int width, int height) ImageSize(string image)
    {
        if (string.IsNullOrEmpty(image)) return (0, 0);
        if (imageSizes.TryGetValue(image, out var known)) return known;
        (int, int) size = (16, 16);
        if (XuiSkin.TryGetTexture(image, out SkinTexture tex))
        {
            foreach (string rel in XuiSkin.TextureFileCandidates(tex.File, "firestorm", null))
            {
                string path = FindUp(rel);
                if (path != null && ReadSize(path, out int w, out int h))
                {
                    size = (w, h);
                    break;
                }
            }
        }
        imageSizes[image] = size;
        return size;
    }

    static string SourceDir([System.Runtime.CompilerServices.CallerFilePath] string file = "") => Path.GetDirectoryName(file);

    static string FindUp(string rel)
    {
        // <repo>/indra/newview/<rel>, from the tool's source folder (its build output is outside the repository) and
        // the working folder upwards
        foreach (string start in new[] { SourceDir(), Directory.GetCurrentDirectory() })
        {
            for (DirectoryInfo d = string.IsNullOrEmpty(start) ? null : new DirectoryInfo(start); d != null; d = d.Parent)
            {
                string p = Path.Combine(d.FullName, "indra", "newview", rel);
                if (File.Exists(p)) return p;
            }
        }
        return null;
    }

    static bool ReadSize(string path, out int w, out int h)
    {
        w = h = 0;
        byte[] b = new byte[32];
        using (FileStream f = File.OpenRead(path))
        {
            if (f.Read(b, 0, b.Length) < 24) return false;
        }
        if (b[0] == 0x89 && b[1] == (byte)'P' && b[2] == (byte)'N' && b[3] == (byte)'G')
        {
            w = (b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19];
            h = (b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23];
            return true;
        }
        if (path.EndsWith(".tga", StringComparison.OrdinalIgnoreCase))
        {
            w = b[12] | (b[13] << 8);
            h = b[14] | (b[15] << 8);
            return true;
        }
        return false;
    }

    public int LineHeight(string font)
    {
        if (font != null && lineHeights.TryGetValue(font, out int h)) return h;
        Missing.Add($"line height {font}");
        return LLUIContext.DefaultLineHeight(font);
    }

    public void LayoutLines(string text, string font, int availableWidth, bool wrap, List<LLTextLine> lines)
    {
        if (layouts.TryGetValue((text, font), out var variants) || layouts.TryGetValue((text, ""), out variants))
        {
            List<LLTextLine> pick = null;
            if (wrap)
            {
                foreach (var v in variants.OrderBy(v => v.Count))
                {
                    if (v.All(x => x.Width <= availableWidth)) { pick = v; break; }
                }
            }
            pick ??= variants.OrderBy(v => v.Count).First();
            lines.AddRange(pick);
            return;
        }
        // one line per paragraph (llui's widths when known)
        int start = 0;
        foreach (string para in text.Split('\n'))
        {
            lines.Add(new LLTextLine { Width = Width(para, font), Height = LineHeight(font), Start = start, End = start + para.Length + 1 });
            start += para.Length + 1;
        }
    }
}

static class Program
{
    static readonly List<string> diffs = new();
    static int failures;

    static string NormClass(string t)
    {
        t = t.Split("::").Last();
        return t switch
        {
            "LLViewerTextEditor" => "LLTextEditor",
            "LLDragHandleTop" => "LLDragHandle",
            _ => t,
        };
    }

    static void Report(string s)
    {
        diffs.Add(s);
        failures++;
    }

    static void Compare(LLView v, JsonElement d, string path, bool root, bool checkClass)
    {
        var r = d.GetProperty("r");
        int[] lr = { r[0].GetInt32(), r[1].GetInt32(), r[2].GetInt32(), r[3].GetInt32() };
        int[] mine = { v.Rect.Left, v.Rect.Bottom, v.Rect.Width, v.Rect.Height };
        if (root) { mine[0] = lr[0]; mine[1] = lr[1]; }
        if (mine[0] != lr[0] || mine[1] != lr[1] || mine[2] != lr[2] || mine[3] != lr[3])
        {
            Report($"  {path}: C# [{string.Join(", ", mine)}] llui [{string.Join(", ", lr)}]");
        }
        if (checkClass)
        {
            string lc = NormClass(d.GetProperty("t").GetString());
            string cc = v.GetType().Name;
            if (lc != cc)
            {
                Report($"  {path}: class C# {cc} llui {lc}");
            }
            if (!root && d.TryGetProperty("v", out var vis) && vis.GetBoolean() != v.Visible)
            {
                Report($"  {path}: visible C# {v.Visible} llui {vis.GetBoolean()}");
            }
            if (!root && d.TryGetProperty("f", out var fl) && fl.GetInt32() != (int)v.Follows)
            {
                Report($"  {path}: follows C# 0x{(int)v.Follows:X2} llui 0x{fl.GetInt32():X2}");
            }
        }
        var kids = new List<JsonElement>();
        if (d.TryGetProperty("c", out JsonElement cs))
        {
            foreach (var c in cs.EnumerateArray()) kids.Add(c);
        }
        else
        {
            return;     // llui's snapshot lists no children of a hidden view
        }
        // match children by base name; among duplicates prefer the one with the same rect, then the same order
        var used = new HashSet<int>();
        foreach (LLView child in v.Children)
        {
            int pick = -1;
            for (int i = 0; i < kids.Count; i++)
            {
                if (used.Contains(i) || kids[i].GetProperty("n").GetString().Split('#')[0] != child.Name) continue;
                var r2 = kids[i].GetProperty("r");
                bool same = r2[0].GetInt32() == child.Rect.Left && r2[1].GetInt32() == child.Rect.Bottom
                            && r2[2].GetInt32() == child.Rect.Width && r2[3].GetInt32() == child.Rect.Height;
                if (pick < 0 || same) pick = i;
                if (same) break;
            }
            if (pick >= 0)
            {
                used.Add(pick);
                Compare(child, kids[pick], path + "/" + child.Name, false, checkClass);
            }
            else if (checkClass)
            {
                Report($"  {path}/{child.Name}: C# only ({child.GetType().Name})");
            }
        }
        if (checkClass)
        {
            for (int i = 0; i < kids.Count; i++)
            {
                if (!used.Contains(i))
                {
                    Report($"  {path}/{kids[i].GetProperty("n").GetString()}: llui only ({NormClass(kids[i].GetProperty("t").GetString())})");
                }
            }
        }
    }

    static int Count(LLView v) => 1 + v.Children.Sum(Count);

    static void Frames(LLView view, int n)
    {
        for (int i = 0; i < n; i++)
        {
            LLSmoothInterpolation.UpdateInterpolants(1f);
            view.UpdateLayout();
        }
    }

    static void Resize(LLView view, int w, int h)
    {
        if (view is LLFloater f) f.ResizeByUser(w, h);
        else view.Reshape(w, h);
    }

    // The renderer's names for a mirrored floater's views (CrystalFrost XuiUniqueNames): "<name>#n" for repeats, in
    // XUI order, not inside compound widgets. One line per view: name, class, from XUI, visible chain.
    static void WriteNames(LLView root, string path, HashSet<string> skipPanels)
    {
        var seen = new Dictionary<string, int>();
        var lines = new List<string>();
        void Walk(LLView v, bool isRoot, bool shown)
        {
            string name = v.Name;
            if (!isRoot && v is LLPanel && v.Parent is LLTabContainer && skipPanels.Contains(v.Name)) return;
            if (!isRoot && v.FromXui && !string.IsNullOrEmpty(v.Name))
            {
                seen.TryGetValue(v.Name, out int n);
                seen[v.Name] = ++n;
                if (n > 1) name = v.Name + "#" + n;
                lines.Add(name + "	" + v.GetType().Name + "	" + (shown && v.Visible));
            }
            if (!isRoot && (v is LLButton || v is LLCheckBoxCtrl || v is LLComboBox || v is LLLineEditor || v is LLSearchEditor
                || v is LLTextBase || v is LLScrollListCtrl || v is LLSliderCtrl || v is LLSlider || v is LLSpinCtrl
                || v is LLRadioGroup || v is LLColorSwatchCtrl || v is LLTextureCtrl)) return;
            foreach (LLView c in v.Children) Walk(c, false, shown && v.Visible);
        }
        Walk(root, true, true);
        File.WriteAllLines(path, lines);
    }

    static int Main(string[] args)
    {
        string file = null, dumps = null;
        int[] resize = null, min = null;
        bool checkClass = true;
        string[] insert = null;
        string[] panelFile = null;
        string namesOut = null;
        HashSet<string> skipPanels = new();
        int maxShow = 400;
        for (int i = 0; i < args.Length; i++)
        {
            switch (args[i])
            {
                case "--file": file = args[++i]; break;
                case "--dumps": dumps = args[++i]; break;
                case "--resize": resize = new[] { int.Parse(args[++i]), int.Parse(args[++i]) }; break;
                case "--min": min = new[] { int.Parse(args[++i]), int.Parse(args[++i]) }; break;
                case "--no-class": checkClass = false; break;
                case "--max": maxShow = int.Parse(args[++i]); break;
                case "--insert": insert = new[] { args[++i], args[++i], args[++i] }; break;
                case "--panel": panelFile = new[] { args[++i], args[++i] }; break;
                case "--names": namesOut = args[++i]; break;
                case "--skip-panels": skipPanels = new HashSet<string>(args[++i].Split(',')); break;
            }
        }
        if (file == null || dumps == null)
        {
            Console.WriteLine("usage: layoutcheck --file <xui file> --dumps <dir> [--resize W H] [--min W H] [--no-class] [--max N]");
            return 2;
        }
        XuiNode node = XuiFiles.Get(file);
        if (node == null)
        {
            Console.WriteLine($"{file} is not generated: add it to FILES in xui_layout_gen.py and run the generator");
            return 2;
        }
        if (panelFile != null)
        {
            XuiNode panelNode = XuiFiles.Get(panelFile[1]);
            XuiNode merged = XuiPanelReference.WithPanelFile(node, panelFile[0], panelNode);
            if (panelNode == null || ReferenceEquals(merged, node))
            {
                Console.WriteLine($"cannot build {panelFile[1]} into the panel {panelFile[0]}");
                return 2;
            }
            node = merged;
        }

        var docs = new List<(string name, JsonDocument doc)>();
        var metrics = new Metrics();
        foreach (string name in new[] { "construct", "layout", "large", "min" })
        {
            string path = Path.Combine(dumps, name + ".json");
            if (!File.Exists(path)) continue;
            var doc = JsonDocument.Parse(File.ReadAllText(path));
            if (doc.RootElement.ValueKind != JsonValueKind.Object)
            {
                Console.WriteLine($"{name}.json is empty: llui could not build {file}");
                failures++;
                continue;
            }
            docs.Add((name, doc));
            metrics.Load(doc.RootElement);
        }

        foreach (var (name, doc) in docs)
        {
            var builder = new XuiViewBuilder { TextMeasure = metrics };
            // the bottom tray's chat bar stack: Firestorm's per-account default sizes (LLLayoutStack save_sizes)
            builder.SavedSizes = n => n == "layout_size_chat_bar_stack" ? new List<int> { 400, 600 } : null;
            LLView view = builder.Build(node);
            if (insert != null)
            {
                // e.g. LLFloaterTools::postBuild: FSPanelFace (buildFromFile) added at PANEL_FACE
                XuiNode panelNode = XuiFiles.Get(insert[0]);
                if (panelNode == null || !(builder.Build(panelNode) is LLPanel panel)
                    || !(view.FindChild(insert[1]) is LLTabContainer tabs))
                {
                    Console.WriteLine($"cannot insert {insert[0]} into {insert[1]}");
                    return 2;
                }
                tabs.AddTabPanel(panel, panel.PanelLabel, false, 0, (LLTabContainer.InsertionPoint)int.Parse(insert[2]));
            }
            if (name != "construct") Frames(view, 6);
            if (name == "large" && resize != null) { Resize(view, resize[0], resize[1]); Frames(view, 6); }
            if (name == "min" && min != null) { Resize(view, min[0], min[1]); Frames(view, 6); }
            if (namesOut != null && (name == "layout" || !docs.Any(d => d.name == "layout")))
            {
                WriteNames(view, namesOut, skipPanels);
            }
            Console.WriteLine($"{file} {name} ({Count(view)} C# views):");
            diffs.Clear();
            Compare(view, doc.RootElement, view.Name, true, checkClass);
            foreach (string s in diffs.Take(maxShow)) Console.WriteLine(s);
            Console.WriteLine(diffs.Count == 0 ? "  matches llui" : $"  {diffs.Count} differences");
        }
        foreach (string m in metrics.Missing.Take(30)) Console.WriteLine("  missing metric: " + m);
        return failures == 0 ? 0 : 1;
    }
}
