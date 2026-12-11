// libcrystalfrost - notification windows the C# ports raise themselves (LLNotificationsUtil::add in the moved
// teleport code). The only hand-over to Unity: a ConcurrentQueue of (id, json) where json has the shape of the
// library's CF_EVENT_NOTIFICATION description (port/cf_notify_bridge.cpp; NotificationInfo in the renderer) and null
// means "close the window". Ids start with "cs:". Respond() is thread-safe: the answer is queued for the teleport
// worker, which runs the notification's functor (lure_callback ...) there, as Firestorm runs it on the main loop.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Text.RegularExpressions;
using System.Threading;

namespace CrystalFrost.Runtime.Teleport
{
    /// <summary>A user's answer, as LLNotificationsUtil::getSelectedOption() sees it.</summary>
    public sealed class NotificationResponse
    {
        /// <summary>The pressed button's form index; -1 when the window closed without a button.</summary>
        public int Option = -1;
        public string ButtonName;
        /// <summary>The form's line editor text ("message" of TeleportRequest / OfferTeleport).</summary>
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
        private static readonly Dictionary<string, Pending> sPending = new Dictionary<string, Pending>(); // worker only
        private static long sNextId;

        /// <summary>Set by TeleportService: wakes the worker when an answer arrives.</summary>
        internal static AutoResetEvent Wake;

        // ---- Unity side (main thread; never blocks) ----

        /// <summary>The next window to show (json) or close (json == null). False when there is none.</summary>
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

        /// <summary>
        /// The user's answer, as cf_ui_input {"op":"notification"} carries it for the library's windows:
        /// action "button" (name = the button's name, text = the field's text), "close" or "faded".
        /// </summary>
        public static void Respond(string id, string action, string name, string text)
        {
            if (string.IsNullOrEmpty(id) || !id.StartsWith(IdPrefix, StringComparison.Ordinal)) return;
            sAnswers.Enqueue(new Answer(id, action ?? "close", name, text));
            Wake?.Set();
        }

        public static bool IsClientId(string id) => id != null && id.StartsWith(IdPrefix, StringComparison.Ordinal);

        // ---- worker side ----

        /// <summary>LLNotificationsUtil::add(name, args, payload, functor). Null when the template is missing.</summary>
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
            // the template's sound (llnotifications.cpp: the "sound" attribute is played when the notification is added)
            if (!string.IsNullOrEmpty(t.Sound)) TeleportService.Op("ui_sound", JsonValue.Object().Set("name", t.Sound));
            return id;
        }

        /// <summary>LLNotifications::forceResponse(Params(name).payload(payload), option): the functor, no window.</summary>
        internal static void ForceResponse(JsonValue payload, int option, Action<JsonValue, NotificationResponse> functor)
        {
            functor?.Invoke(payload ?? JsonValue.Object(), new NotificationResponse { Option = option });
        }

        internal static void Close(string id)
        {
            if (id != null && sPending.Remove(id)) sOut.Enqueue(new KeyValuePair<string, string>(id, null));
        }

        /// <summary>Runs the answers that arrived (worker loop).</summary>
        internal static void DrainAnswers()
        {
            while (sAnswers.TryDequeue(out Answer a))
            {
                if (!sPending.TryGetValue(a.Id, out Pending p)) continue;     // already answered / closed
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
                    if (p.Template.Buttons.Count == 0) response.Option = 0;    // the default OK button
                }
                else if (!p.Alert)
                {
                    // a toast closed or faded without an answer: Firestorm keeps the notification (the notification
                    // well) and runs no functor. CF-PORT-NEXT(UI): the notification well.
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

        /// <summary>
        /// A notification another C# port raises on Unity's main thread (the appearance panels): the window description
        /// of template <paramref name="name"/> with args (null: no template). The caller shows it and answers it itself;
        /// <see cref="OptionOf"/> maps the pressed button to LLNotificationsUtil::getSelectedOption's index.
        /// </summary>
        public static string DescribeTemplate(string id, string name, JsonValue args)
        {
            NotificationTemplate t = TeleportStrings.Template(name);
            if (t == null)
            {
                return null;
            }
            bool alert = t.Type == "alert" || t.Type == "alertmodal";
            JsonValue d = Describe(id, t, args ?? JsonValue.Object(), alert, null);
            if (!string.IsNullOrEmpty(t.InputName))
            {
                d.Set("textbox", true);
                d.Set("field", JsonValue.Object().Set("name", t.InputName)
                    .Set("value", TeleportStrings.Format(t.InputText, args ?? JsonValue.Object())).Set("max_chars", 0));
            }
            return d.ToString();
        }

        /// <summary>LLNotificationsUtil::getSelectedOption: the template's button index of a button name (-1: none).</summary>
        public static int OptionOf(string name, string button)
        {
            NotificationTemplate t = TeleportStrings.Template(name);
            if (t == null || button == null)
            {
                return -1;
            }
            foreach (NotificationButtonTemplate b in t.Buttons)
            {
                if (b.Name == button)
                {
                    return b.Index;
                }
            }
            return t.Buttons.Count == 0 ? 0 : -1;
        }

        // ---- the window description (cf_notify_bridge.cpp's shape) ----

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
                // a form without buttons: the default OK button (toasts) or the implicit close button (alerts)
                buttons.Add(alert
                    ? JsonValue.Object().Set("name", "close").Set("text", TeleportStrings.Global("implicitclosebutton"))
                        .Set("index", 0).Set("default", true).Set("enabled", true).Set("small", false)
                    : JsonValue.Object().Set("name", "").Set("text", "OK")
                        .Set("index", 0).Set("default", true).Set("enabled", true).Set("small", false));
            }
            d.Set("buttons", buttons);
            // CF-PORT-NEXT(UI): the form's <ignore> check box and the notification ignore settings (isIgnored)
            return d;
        }

        private static readonly Regex sLinks = new Regex(
            @"(secondlife:///app/[^\s\]]+|https?://[^\s\]]+)", RegexOptions.Compiled);
        private static readonly Regex sAgent = new Regex(
            @"^secondlife:///app/agent/([0-9a-fA-F-]{36})/", RegexOptions.Compiled);
        private static readonly Regex sIcon = new Regex(@"<icon>[^<]*</icon>", RegexOptions.Compiled);
        private static readonly Regex sNolink = new Regex(@"</?nolink>", RegexOptions.Compiled);

        /// <summary>The message as [{"t", "u"?}] runs; agent SLURLs labelled with the names the caller knows.</summary>
        internal static JsonValue Segments(string text, IDictionary<LLUUID, string> names)
        {
            // CF-PORT-NEXT(UI): the inline <icon> image (the maturity icon) and LLUrlRegistry's full label set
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

        /// <summary>Drops every open window (logout / Stop).</summary>
        internal static void CloseAll()
        {
            foreach (string id in new List<string>(sPending.Keys)) Close(id);
        }
    }
}
