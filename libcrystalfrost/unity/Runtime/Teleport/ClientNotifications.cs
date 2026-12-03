// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Text.RegularExpressions;
using System.Threading;

namespace CrystalFrost.Runtime.Teleport
{
    public sealed class NotificationResponse
    {
        public int Option = -1;
        public string ButtonName;
        public string Text;
    }

    public static class ClientNotifications
    {
        public const string IdPrefix = "cs:";

        private sealed class Pending
        {
            public NotificationTemplate Template;
            public JsonValue Payload;
            public Action<JsonValue, NotificationResponse> Functor;
            public bool Alert;
        }

        private readonly struct Answer
        {
            public readonly string Id, Action, Name, Text;
            public Answer(string id, string action, string name, string text)
            {
                Id = id; Action = action; Name = name; Text = text;
            }
        }

        private static readonly ConcurrentQueue<KeyValuePair<string, string>> sOut =
            new ConcurrentQueue<KeyValuePair<string, string>>();
        private static readonly ConcurrentQueue<Answer> sAnswers = new ConcurrentQueue<Answer>();
        private static readonly Dictionary<string, Pending> sPending = new Dictionary<string, Pending>();
        private static long sNextId;

        internal static AutoResetEvent Wake;


        public static bool TryDequeue(out string id, out string json)
        {
            if (sOut.TryDequeue(out KeyValuePair<string, string> kv))
            {
                id = kv.Key;
                json = kv.Value;
                return true;
            }
            id = null;
            json = null;
            return false;
        }

        public static void Respond(string id, string action, string name, string text)
        {
            if (string.IsNullOrEmpty(id) || !id.StartsWith(IdPrefix, StringComparison.Ordinal)) return;
            sAnswers.Enqueue(new Answer(id, action ?? "close", name, text));
            Wake?.Set();
        }

        public static bool IsClientId(string id) => id != null && id.StartsWith(IdPrefix, StringComparison.Ordinal);


        internal static string Add(string name, JsonValue args, JsonValue payload = null,
            Action<JsonValue, NotificationResponse> functor = null, IDictionary<LLUUID, string> names = null)
        {
            NotificationTemplate t = TeleportStrings.Template(name);
            if (t == null)
            {
                TeleportService.Log("WARNING", "Notification template not found: " + name);
                return null;
            }
            string id = IdPrefix + Interlocked.Increment(ref sNextId);
            bool alert = t.Type == "alert" || t.Type == "alertmodal";
            sPending[id] = new Pending { Template = t, Payload = payload ?? JsonValue.Object(), Functor = functor, Alert = alert };
            sOut.Enqueue(new KeyValuePair<string, string>(id, Describe(id, t, args, alert, names).ToString()));
            if (!string.IsNullOrEmpty(t.Sound)) TeleportService.Op("ui_sound", JsonValue.Object().Set("name", t.Sound));
            return id;
        }

        internal static void ForceResponse(JsonValue payload, int option, Action<JsonValue, NotificationResponse> functor)
        {
            functor?.Invoke(payload ?? JsonValue.Object(), new NotificationResponse { Option = option });
        }

        internal static void Close(string id)
        {
            if (id != null && sPending.Remove(id)) sOut.Enqueue(new KeyValuePair<string, string>(id, null));
        }

        internal static void DrainAnswers()
        {
            while (sAnswers.TryDequeue(out Answer a))
            {
                if (!sPending.TryGetValue(a.Id, out Pending p)) continue;
                sPending.Remove(a.Id);
                sOut.Enqueue(new KeyValuePair<string, string>(a.Id, null));
                var response = new NotificationResponse { Text = a.Text };
                if (a.Action == "button")
                {
                    response.ButtonName = a.Name;
                    foreach (NotificationButtonTemplate b in p.Template.Buttons)
                    {
                        if (b.Name == a.Name) { response.Option = b.Index; break; }
                    }
                    if (p.Template.Buttons.Count == 0) response.Option = 0;
                }
                else if (!p.Alert)
                {
                    continue;
                }
                try
                {
                    p.Functor?.Invoke(p.Payload, response);
                }
                catch (Exception e)
                {
                    TeleportService.Log("WARNING", "Notification functor " + p.Template.Name + " threw: " + e);
                }
            }
        }


        private static JsonValue Describe(string id, NotificationTemplate t, JsonValue args, bool alert,
            IDictionary<LLUUID, string> names)
        {
            JsonValue d = JsonValue.Object()
                .Set("id", id)
                .Set("kind", alert ? "alert" : "toast")
                .Set("name", t.Name)
                .Set("type", t.Type)
                .Set("title", TeleportStrings.Format(t.Label, args))
                .Set("modal", t.Type == "alertmodal")
                .Set("caution", t.Priority == "high" || t.Priority == "critical")
                .Set("trusted", true)
                .Set("can_fade", !alert && t.FadeToast)
                .Set("force_show", false)
                .Set("persist", false)
                .Set("message", Segments(TeleportStrings.Format(t.Text, args), names));

            JsonValue buttons = JsonValue.Array();
            foreach (NotificationButtonTemplate b in t.Buttons)
            {
                buttons.Add(JsonValue.Object()
                    .Set("name", b.Name).Set("text", b.Text).Set("index", b.Index)
                    .Set("default", b.Default).Set("enabled", true).Set("small", false));
            }
            if (t.Buttons.Count == 0)
            {
                buttons.Add(alert
                    ? JsonValue.Object().Set("name", "close").Set("text", TeleportStrings.Global("implicitclosebutton"))
                        .Set("index", 0).Set("default", true).Set("enabled", true).Set("small", false)
                    : JsonValue.Object().Set("name", "").Set("text", "OK")
                        .Set("index", 0).Set("default", true).Set("enabled", true).Set("small", false));
            }
            d.Set("buttons", buttons);
            return d;
        }

        private static readonly Regex sLinks = new Regex(
            @"(secondlife:///app/[^\s\]]+|https?://[^\s\]]+)", RegexOptions.Compiled);
        private static readonly Regex sAgent = new Regex(
            @"^secondlife:///app/agent/([0-9a-fA-F-]{36})/", RegexOptions.Compiled);
        private static readonly Regex sIcon = new Regex(@"<icon>[^<]*</icon>", RegexOptions.Compiled);
        private static readonly Regex sNolink = new Regex(@"</?nolink>", RegexOptions.Compiled);

        internal static JsonValue Segments(string text, IDictionary<LLUUID, string> names)
        {
            text = sNolink.Replace(sIcon.Replace(text ?? string.Empty, ""), "");
            JsonValue segs = JsonValue.Array();
            int pos = 0;
            foreach (Match m in sLinks.Matches(text))
            {
                if (m.Index > pos) segs.Add(JsonValue.Object().Set("t", text.Substring(pos, m.Index - pos)));
                string url = m.Value;
                string label = url;
                Match am = sAgent.Match(url);
                if (am.Success && names != null && LLUUID.TryParse(am.Groups[1].Value, out LLUUID aid) &&
                    names.TryGetValue(aid, out string n) && !string.IsNullOrEmpty(n))
                {
                    label = n;
                }
                segs.Add(JsonValue.Object().Set("t", label).Set("u", url));
                pos = m.Index + m.Length;
            }
            if (pos < text.Length) segs.Add(JsonValue.Object().Set("t", text.Substring(pos)));
            return segs;
        }

        internal static void CloseAll()
        {
            foreach (string id in new List<string>(sPending.Keys)) Close(id);
        }
    }
}
