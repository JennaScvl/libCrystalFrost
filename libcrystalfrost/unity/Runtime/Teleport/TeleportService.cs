// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Threading;
using CrystalFrost.Runtime.Audio;

namespace CrystalFrost.Runtime.Teleport
{
    internal static class TpClock
    {
        private static readonly Stopwatch sClock = Stopwatch.StartNew();
        public static long Ms => sClock.ElapsedMilliseconds;
    }

    public static class TeleportService
    {
        private static Thread sThread;
        private static volatile bool sRun;
        private static readonly AutoResetEvent sWake = new AutoResetEvent(false);
        private static long sOpsSent;
        private static string sLastStatus;

        private static AgentSnapshot sSnapshot;
        private static LLAgentTeleport sAgent;
        private static TeleportMessages sMessages;
        private static LureOffers sLures;
        private static bool sWasLoggedIn;
        private static readonly ConcurrentQueue<Action> sPosted = new ConcurrentQueue<Action>();

        public static string LastError { get; private set; }

        public static bool IsRunning => sThread != null && sThread.IsAlive;

        public static void Start(string dataRoot)
        {
            if (IsRunning) return;
            LastError = null;
            sRun = true;
            ClientNotifications.Wake = sWake;
            sThread = new Thread(() => Run(dataRoot)) { IsBackground = true, Name = "CrystalFrost Teleport" };
            sThread.Start();
            ParcelMusicService.Start();
        }

        public static void Stop()
        {
            sRun = false;
            sWake.Set();
            ParcelMusicService.Stop();
        }

        internal static void Post(Action a)
        {
            if (a == null) return;
            sPosted.Enqueue(a);
            sWake.Set();
        }

        private static void PollSnapshot()
        {
            if (!sSnapshot.Poll()) return;
            ParcelMusicService.PublishSnapshot(sSnapshot.Root);
            CrystalFrost.Runtime.Media.MediaService.PublishAgentSnapshot(sSnapshot.Root);
            bool loggedIn = sSnapshot.LoggedIn;
            if (sWasLoggedIn && !loggedIn)
            {
                sAgent = new LLAgentTeleport(sSnapshot);
                sMessages = new TeleportMessages(sSnapshot, sAgent);
                sLures = new LureOffers(sSnapshot, sAgent);
                ClientNotifications.CloseAll();
            }
            sWasLoggedIn = loggedIn;
        }

        private static void Run(string dataRoot)
        {
            try
            {
                TeleportStrings.Load(dataRoot);
                sSnapshot = new AgentSnapshot();
                sAgent = new LLAgentTeleport(sSnapshot);
                sMessages = new TeleportMessages(sSnapshot, sAgent);
                sLures = new LureOffers(sSnapshot, sAgent);
                RlvTeleport.Snapshot = sSnapshot;
                if (TeleportStrings.LoadError != null) Log("WARNING", "Teleport strings: " + TeleportStrings.LoadError);

                foreach (string name in TeleportMessages.Subscribed) TeleportNative.Subscribe(name);
                foreach (string name in ParcelMediaMessages) TeleportNative.Subscribe(name);

                bool wasSynced = true;
                sWasLoggedIn = false;
                while (sRun)
                {
                    PollSnapshot();
                    sAgent.SyncStateFromSnapshot();

                    bool synced = sSnapshot.MaturitySynced;
                    if (synced && !wasSynced) sAgent.OnMaturitySynced();
                    wasSynced = synced;

                    string req;
                    while (sRun && (req = TeleportNative.PollRequest()) != null) HandleRequest(JsonValue.Parse(req));

                    string msg;
                    while (sRun && (msg = TeleportNative.PollMessage()) != null) HandleMessage(JsonValue.Parse(msg));

                    Action posted;
                    while (sRun && sPosted.TryDequeue(out posted))
                    {
                        try { posted(); }
                        catch (Exception e) { Log("WARNING", "Posted action threw: " + e); }
                    }

                    ClientNotifications.DrainAnswers();
                    PublishStatus();

                    sWake.WaitOne(5);
                }
            }
            catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException)
            {
                LastError = "libcrystalfrost has no API 65 teleport entry points: " + e.Message;
            }
            catch (Exception e)
            {
                LastError = e.ToString();
                try { Log("WARNING", "Teleport worker stopped: " + e); } catch (Exception) { }
            }
        }

        private static void HandleRequest(JsonValue r)
        {
            if (!r.IsObject) return;
            RlvTeleport.CurrentObject = r["rlv_object"].AsUUID();
            RlvTeleport.CurrentCommandIsTpTo = r["rlv_command"].AsString() == "tpto";
            RlvTeleport.ForceTpOverride = r["force_tp"].AsBool();
            try
            {
                switch (r["op"].AsString())
                {
                    case "landmark":
                        sAgent.TeleportViaLandmark(r["asset"].AsUUID(),
                            r["pos_global"].IsArray ? r["pos_global"].AsVec3d() : (LLVector3d?)null);
                        break;
                    case "home":
                        sAgent.TeleportViaLandmark(LLUUID.Null);
                        break;
                    case "lure":
                        sAgent.TeleportViaLure(r["lure_id"].AsUUID(), r["godlike"].AsBool());
                        break;
                    case "location":
                        sAgent.TeleportViaLocation(r["pos_global"].AsVec3d());
                        break;
                    case "location_look_at":
                        sAgent.TeleportViaLocationLookAt(r["pos_global"].AsVec3d(), r["look_at"].AsVec3(),
                            r["camera_at"].IsArray ? r["camera_at"].AsVec3() : LLVector3.x_axis);
                        break;
                    case "cancel":
                        sAgent.TeleportCancel();
                        break;
                    case "restart_failed":
                        sAgent.RestartFailedTeleportRequest();
                        break;
                    case "clear":
                        sAgent.ClearTeleportRequest();
                        break;
                    case "cleanup":
                        sAgent.ResetForLogout();
                        break;
                    case "teleport_finished":
                        sAgent.HandleTeleportFinished();
                        break;
                    case "teleport_failed":
                        sAgent.HandleTeleportFailed();
                        break;
                    case "schedule_tp_im":
                        sAgent.SheduleTeleportIM();
                        break;
                    case "parcel_music":
                    case "stream_toggle":
                    case "audio_teleport_started":
                    case "audio_teleport_finished":
                    case "audio_teleport_failed":
                        PollSnapshot();
                        ParcelMusicService.Request(r, sSnapshot.Root);
                        break;
                    case "slurl":
                        sLures.OnSlurl(r["token"].AsLong(), r["slurl"].AsString());
                        break;
                    default:
                        Log("WARNING", "Unknown teleport request: " + r);
                        break;
                }
            }
            finally
            {
                RlvTeleport.CurrentObject = LLUUID.Null;
                RlvTeleport.CurrentCommandIsTpTo = false;
                RlvTeleport.ForceTpOverride = false;
            }
        }

        private static readonly string[] ParcelMediaMessages = { "ParcelMediaCommandMessage", "ParcelMediaUpdate" };

        private static void HandleMessage(JsonValue m)
        {
            if (!m.IsObject) return;
            string name = m["name"].AsString();
            if (Array.IndexOf(ParcelMediaMessages, name) >= 0)
            {
                CrystalFrost.Runtime.Media.MediaService.OnParcelMediaMessage(m);
                return;
            }
            if (sMessages.Dispatch(m)) return;
            if (sLures.Dispatch(m)) return;
            Log("DEBUG", "Unhandled message " + m["name"].AsString());
        }


        public static long Op(string op, JsonValue args = null)
        {
            JsonValue o = JsonValue.Object().Set("op", op);
            if (args != null)
            {
                foreach (KeyValuePair<string, JsonValue> kv in args.Members) o.Set(kv.Key, kv.Value);
            }
            TeleportNative.Op(o);
            return Interlocked.Increment(ref sOpsSent);
        }

        public static void SendMessage(string name, JsonValue blocks)
        {
            TeleportNative.Send(JsonValue.Object()
                .Set("name", name).Set("reliable", true).Set("host", "agent").Set("blocks", blocks));
        }

        public static void ImReply(LLUUID to, string text, int dialog, LLUUID session)
        {
            Op("im_reply", JsonValue.Object()
                .Set("to", to).Set("text", text ?? "").Set("dialog", dialog).Set("session", session));
        }

        public static void Log(string level, string text)
        {
            if (level == "DEBUG") return;
            Op("log", JsonValue.Object().Set("level", level).Set("text", text));
        }

        public static void PublishStatus()
        {
            if (sAgent == null) return;
            string status = sAgent.Status().ToString();
            if (status == sLastStatus) return;
            sLastStatus = status;
            TeleportNative.PublishStatus(JsonValue.Parse(status));
        }
    }
}
