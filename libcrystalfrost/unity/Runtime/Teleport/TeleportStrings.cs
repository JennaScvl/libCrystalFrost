// libcrystalfrost - the text the teleport port shows, read from the library's skin files (dataRoot =
// StreamingAssets/libcrystalfrost, passed to TeleportService.Start; no UnityEngine on the worker):
//   teleport_strings.xml  LLAgent::parseTeleportMessages() -> sTeleportErrorMessages / sTeleportProgressMessages
//   rlva_strings.xml      RlvStrings::loadFromFile() (the "strings" map; getString returns the last value)
//   strings.xml           LLTrans::getString() for the few strings the moved code uses
//   notifications.xml     the templates of the notifications the moved code adds (text, label, type, form buttons,
//                         <usetemplate> forms with their $substitutions)
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Xml;

namespace CrystalFrost.Runtime.Teleport
{
    public sealed class NotificationButtonTemplate
    {
        public string Name;
        public string Text;
        public int Index;
        public bool Default;
    }

    public sealed class NotificationTemplate
    {
        public string Name;
        public string Type;
        public string Label;
        public string Text;
        public string Priority;
        public string Sound;
        public bool FadeToast = true;
        public bool HasIgnore;
        /// <summary>The form's text input (LLNotificationForm "input"): its name, the default text (null: none).</summary>
        public string InputName;
        public string InputText;
        public readonly List<NotificationButtonTemplate> Buttons = new List<NotificationButtonTemplate>();
    }

    public static class TeleportStrings
    {
        public static readonly Dictionary<string, string> TeleportErrorMessages = new Dictionary<string, string>();
        public static readonly Dictionary<string, string> TeleportProgressMessages = new Dictionary<string, string>();
        private static readonly Dictionary<string, string> sRlvStrings = new Dictionary<string, string>();
        private static readonly Dictionary<string, string> sTrans = new Dictionary<string, string>();
        private static readonly Dictionary<string, NotificationTemplate> sTemplates =
            new Dictionary<string, NotificationTemplate>();
        private static readonly Dictionary<string, string> sGlobals = new Dictionary<string, string>();

        public static string LoadError { get; private set; }

        /// <summary>Reads the skin files under dataRoot (skins/default/xui/en). Safe to call again.</summary>
        public static void Load(string dataRoot)
        {
            LoadError = null;
            string dir = FindXuiDir(dataRoot);
            if (dir == null)
            {
                LoadError = "skins/default/xui/en not found under " + dataRoot;
                return;
            }
            Try(() => ParseTeleportMessages(Path.Combine(dir, "teleport_strings.xml")));
            Try(() => LoadRlvStrings(Path.Combine(dir, "rlva_strings.xml")));
            Try(() => LoadTrans(Path.Combine(dir, "strings.xml")));
            Try(() => LoadNotifications(Path.Combine(dir, "notifications.xml")));
        }

        private static void Try(Action a)
        {
            try { a(); }
            catch (Exception e) { LoadError = (LoadError == null ? "" : LoadError + "; ") + e.Message; }
        }

        private static string FindXuiDir(string dataRoot)
        {
            if (string.IsNullOrEmpty(dataRoot)) return null;
            foreach (string d in new[]
                     {
                         Path.Combine(dataRoot, "skins", "default", "xui", "en"),
                         Path.Combine(dataRoot, "libcrystalfrost", "skins", "default", "xui", "en"),
                         dataRoot,
                     })
            {
                if (File.Exists(Path.Combine(d, "teleport_strings.xml"))) return d;
            }
            return null;
        }

        private static XmlDocument LoadXml(string path)
        {
            var doc = new XmlDocument { XmlResolver = null };
            using (var reader = XmlReader.Create(path, new XmlReaderSettings { DtdProcessing = DtdProcessing.Ignore }))
                doc.Load(reader);
            return doc;
        }

        /// <summary>LLXMLNode::getTextContents(), as the skin files use it: the text, lines trimmed of indentation.</summary>
        public static string TextContents(string raw)
        {
            if (raw == null) return string.Empty;
            string[] lines = raw.Replace("\r\n", "\n").Split('\n');
            var sb = new StringBuilder();
            for (int i = 0; i < lines.Length; i++)
            {
                if (i > 0) sb.Append('\n');
                sb.Append(lines[i].TrimStart(' ', '\t').TrimEnd(' ', '\t'));
            }
            return sb.ToString().Trim('\n', ' ', '\t');
        }

        private static string DirectText(XmlNode node)
        {
            var sb = new StringBuilder();
            foreach (XmlNode c in node.ChildNodes)
            {
                if (c.NodeType == XmlNodeType.Text || c.NodeType == XmlNodeType.CDATA ||
                    c.NodeType == XmlNodeType.Whitespace || c.NodeType == XmlNodeType.SignificantWhitespace)
                {
                    sb.Append(c.Value);
                }
            }
            return TextContents(sb.ToString());
        }

        // llagent.cpp LLAgent::parseTeleportMessages()
        private static void ParseTeleportMessages(string path)
        {
            XmlDocument doc = LoadXml(path);
            XmlElement root = doc.DocumentElement;
            if (root == null || root.Name != "teleport_messages")
                throw new InvalidDataException("Invalid teleport string XML file: " + path);
            foreach (XmlNode set in root.ChildNodes)
            {
                if (!(set is XmlElement messageSet) || messageSet.Name != "message_set") continue;
                Dictionary<string, string> map = null;
                string setName = messageSet.GetAttribute("name");
                if (setName == "errors") map = TeleportErrorMessages;
                else if (setName == "progress") map = TeleportProgressMessages;
                if (map == null) continue;
                foreach (XmlNode m in messageSet.ChildNodes)
                {
                    if (m is XmlElement message && message.Name == "message" && message.HasAttribute("name"))
                        map[message.GetAttribute("name")] = TextContents(message.InnerText);
                }
            }
        }

        // rlvcommon.cpp RlvStrings::loadFromFile(): the "strings" map, each entry's "value"
        private static void LoadRlvStrings(string path)
        {
            XmlDocument doc = LoadXml(path);
            if (doc.DocumentElement == null) return;
            JsonValue root = null;
            foreach (XmlNode n in doc.DocumentElement.ChildNodes)
            {
                if (n is XmlElement e) { root = LLSDText.FromXml(e); break; }
            }
            if (root == null) return;
            foreach (KeyValuePair<string, JsonValue> kv in root["strings"].Members)
            {
                JsonValue v = kv.Value["value"];
                sRlvStrings[kv.Key] = v.IsArray ? v[v.Count - 1].AsString() : v.AsString();
            }
        }

        private static void LoadTrans(string path)
        {
            XmlDocument doc = LoadXml(path);
            if (doc.DocumentElement == null) return;
            foreach (XmlNode n in doc.DocumentElement.ChildNodes)
            {
                if (n is XmlElement e && e.Name == "string" && e.HasAttribute("name"))
                    sTrans[e.GetAttribute("name")] = e.InnerText;
            }
        }

        private static void LoadNotifications(string path)
        {
            XmlDocument doc = LoadXml(path);
            XmlElement root = doc.DocumentElement;
            if (root == null) return;
            var formTemplates = new Dictionary<string, XmlElement>();
            foreach (XmlNode n in root.ChildNodes)
            {
                if (!(n is XmlElement e)) continue;
                if (e.Name == "global") sGlobals[e.GetAttribute("name")] = DirectText(e);
                else if (e.Name == "template")
                {
                    foreach (XmlNode f in e.ChildNodes)
                        if (f is XmlElement form && form.Name == "form") formTemplates[e.GetAttribute("name")] = form;
                }
            }
            foreach (XmlNode n in root.ChildNodes)
            {
                if (!(n is XmlElement e) || e.Name != "notification") continue;
                var t = new NotificationTemplate
                {
                    Name = e.GetAttribute("name"),
                    Type = e.GetAttribute("type"),
                    Label = e.GetAttribute("label"),
                    Priority = e.GetAttribute("priority"),
                    Sound = e.GetAttribute("sound"),
                    FadeToast = e.GetAttribute("fade_toast") != "false",
                    Text = DirectText(e),
                };
                foreach (XmlNode c in e.ChildNodes)
                {
                    if (!(c is XmlElement ce)) continue;
                    if (ce.Name == "form") ReadForm(t, ce, null);
                    else if (ce.Name == "usetemplate" &&
                             formTemplates.TryGetValue(ce.GetAttribute("name"), out XmlElement form))
                    {
                        ReadForm(t, form, ce);
                    }
                }
                sTemplates[t.Name] = t;
            }
        }

        private static void ReadForm(NotificationTemplate t, XmlElement form, XmlElement usetemplate)
        {
            foreach (XmlNode n in form.ChildNodes)
            {
                if (!(n is XmlElement b)) continue;
                if (b.Name == "ignore") { t.HasIgnore = true; continue; }
                if (b.Name == "input")
                {
                    t.InputName = b.GetAttribute("name");
                    t.InputText = (b.InnerText ?? string.Empty).Trim();
                    continue;
                }
                if (b.Name != "button") continue;
                string text = b.GetAttribute("text");
                if (usetemplate != null && text.StartsWith("$", StringComparison.Ordinal))
                    text = usetemplate.GetAttribute(text.Substring(1));
                int.TryParse(b.GetAttribute("index"), out int index);
                t.Buttons.Add(new NotificationButtonTemplate
                {
                    Name = b.GetAttribute("name"),
                    Text = text,
                    Index = index,
                    Default = b.GetAttribute("default") == "true",
                });
            }
        }

        /// <summary>sTeleportErrorMessages[key] (operator[] semantics: "" when missing).</summary>
        public static string Error(string key) =>
            key != null && TeleportErrorMessages.TryGetValue(key, out string s) ? s : string.Empty;

        /// <summary>sTeleportProgressMessages[key] ("" when missing).</summary>
        public static string Progress(string key) =>
            key != null && TeleportProgressMessages.TryGetValue(key, out string s) ? s : string.Empty;

        /// <summary>RlvStrings::getString().</summary>
        public static string Rlv(string key) =>
            sRlvStrings.TryGetValue(key, out string s) ? s : "(Missing RLVa string)";

        /// <summary>LLTrans::getString().</summary>
        public static string Trans(string key) =>
            sTrans.TryGetValue(key, out string s) ? s : "MissingString(" + key + ")";

        public static string Global(string key) => sGlobals.TryGetValue(key, out string s) ? s : key;

        /// <summary>LLNotifications::templateExists().</summary>
        public static bool TemplateExists(string name) => name != null && sTemplates.ContainsKey(name);

        public static NotificationTemplate Template(string name) =>
            name != null && sTemplates.TryGetValue(name, out NotificationTemplate t) ? t : null;

        /// <summary>LLStringUtil::format() with [KEY] substitutions; unknown keys stay as they are.</summary>
        public static string Format(string text, JsonValue args)
        {
            if (string.IsNullOrEmpty(text) || args == null || !args.IsObject) return text ?? string.Empty;
            var sb = new StringBuilder(text.Length);
            int i = 0;
            while (i < text.Length)
            {
                char c = text[i];
                if (c == '[')
                {
                    int close = text.IndexOf(']', i + 1);
                    if (close > i + 1)
                    {
                        string key = text.Substring(i + 1, close - i - 1);
                        string bare = key.StartsWith("[", StringComparison.Ordinal) ? null : key;
                        if (bare != null && args.Has(bare))
                        {
                            sb.Append(args[bare].AsString());
                            i = close + 1;
                            continue;
                        }
                        if (args.Has("[" + key + "]"))
                        {
                            sb.Append(args["[" + key + "]"].AsString());
                            i = close + 1;
                            continue;
                        }
                    }
                }
                sb.Append(c);
                i++;
            }
            return sb.ToString();
        }

        /// <summary>LLViewerRegion::accessToString().</summary>
        public static string AccessToString(int access)
        {
            switch (access)
            {
                case SimAccess.PG: return Trans("SIM_ACCESS_PG");
                case SimAccess.MATURE: return Trans("SIM_ACCESS_MATURE");
                case SimAccess.ADULT: return Trans("SIM_ACCESS_ADULT");
                case SimAccess.DOWN: return Trans("SIM_ACCESS_DOWN");
                default: return Trans("SIM_ACCESS_MIN");
            }
        }

        /// <summary>LLViewerRegion::getAccessIcon().</summary>
        public static string AccessIcon(int access)
        {
            switch (access)
            {
                case SimAccess.MATURE: return "Parcel_M_Dark";
                case SimAccess.ADULT: return "Parcel_R_Light";
                case SimAccess.PG: return "Parcel_PG_Light";
                default: return "";
            }
        }
    }

    /// <summary>indra_constants.h SIM_ACCESS_*.</summary>
    public static class SimAccess
    {
        public const int MIN = 0;
        public const int PG = 13;
        public const int MATURE = 21;
        public const int ADULT = 42;
        public const int DOWN = 254;
    }
}
