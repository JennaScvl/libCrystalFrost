// libcrystalfrost - the teleport system's own worker thread (API 65). Firestorm's teleport code (LLAgent's teleport
// half, the teleport message handlers, lure offers, the RLVa teleport checks) runs here, never on Unity's main thread
// and never touching UnityEngine. Each loop: the agent snapshot, the library's teleport requests (map, landmarks,
// Home, SLURLs, @tpto, the progress screen's Cancel ...), the subscribed messages, the users' notification answers,
// then the request status for the library's callers; then a short wait (5 ms, or until an answer wakes it).
// Every crossing is lock-free: the library's queues (cf_msg_poll / cf_teleport_poll_request / cf_teleport_op /
// cf_msg_send) and ClientNotifications' ConcurrentQueues.
//
// Requests the library sends (cf_teleport_poll_request), {"op": ...}:
//   landmark {asset, pos_global?}      LLAgent::teleportViaLandmark (pos_global: the landmark's, when the library has
//                                      the asset: doTeleportViaLandmark's is_local test)
//   home                               LLAgent::teleportHome
//   lure {lure_id, godlike}            LLAgent::teleportViaLure
//   location {pos_global}              LLAgent::teleportViaLocation
//   location_look_at {pos_global, look_at, camera_at}   LLAgent::teleportViaLocationLookAt (camera_at: the camera's
//                                      at axis, used when look_at is zero)
//   cancel / restart_failed / clear    teleportCancel / restartFailedTeleportRequest / clearTeleportRequest
//   teleport_finished / teleport_failed   LLViewerParcelMgr's teleport finished / failed signals ->
//                                      LLAgent::handleTeleportFinished / handleTeleportFailed
//   schedule_tp_im                     LLAgent::sheduleTeleportIM
//   slurl {token, slurl}               the answer to the slurl_from_pos_global op (teleport_region_info_cb)
//   Any request may carry "rlv_object" (RlvHandler::getCurrentObject), "rlv_command":"tpto" and "force_tp":true
//   (RlvUtil::isForceTp) when RLVa's @tpto makes it.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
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
        // actions other threads hand to this worker (the parcel music thread's ClientNotifications.Add calls:
        // ClientNotifications' pending table belongs to this thread)
        private static readonly ConcurrentQueue<Action> sPosted = new ConcurrentQueue<Action>();

        /// <summary>Why the worker stopped (an old DLL without API 65, a crash), or null.</summary>
        public static string LastError { get; private set; }

        public static bool IsRunning => sThread != null && sThread.IsAlive;

        /// <summary>
        /// Starts the worker. dataRoot: the library's data folder (StreamingAssets/libcrystalfrost, holding
        /// skins/default/xui/en), read on the worker. Call from Unity's main thread after the library is up; returns
        /// at once.
        /// </summary>
        public static void Start(string dataRoot)
        {
            if (IsRunning) return;
            LastError = null;
            sRun = true;
            ClientNotifications.Wake = sWake;
            sThread = new Thread(() => Run(dataRoot)) { IsBackground = true, Name = "CrystalFrost Teleport" };
            sThread.Start();
            ParcelMusicService.Start();     // parcel music runs on its own thread (it owns the FMOD system)
        }

        /// <summary>Stops the worker (it finishes its current loop). Does not wait for it.</summary>
        public static void Stop()
        {
            sRun = false;
            sWake.Set();
            ParcelMusicService.Stop();
        }

        /// <summary>Runs an action on the teleport worker (any thread; never blocks).</summary>
        internal static void Post(Action a)
        {
            if (a == null) return;
            sPosted.Enqueue(a);
            sWake.Set();
        }

        // sSnapshot.Poll() plus the logout edge, and the new snapshot handed to the parcel music thread
        private static void PollSnapshot()
        {
            if (!sSnapshot.Poll()) return;
            ParcelMusicService.PublishSnapshot(sSnapshot.Root);
            // the media thread's parcel media reads gWarningSettings and the per-account folder from it
            CrystalFrost.Runtime.Media.MediaService.PublishAgentSnapshot(sSnapshot.Root);
            bool loggedIn = sSnapshot.LoggedIn;
            if (sWasLoggedIn && !loggedIn)
            {
                // llagent.cpp LLAgent::cleanup(), the teleport part: a new session starts clean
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
                // parcel media (unity/Runtime/Media/LLViewerParcelMedia.cs): forwarded to the media thread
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
                        sAgent.TeleportViaLandmark(LLUUID.Null);    // llagent.h teleportHome()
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
                    // parcel music (unity/Runtime/Audio): handed to the parcel music thread with the snapshot the
                    // request was made in (the library republishes it just before queueing the request)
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

        // LLViewerParcelMedia's msg->setHandlerFunc messages
        private static readonly string[] ParcelMediaMessages = { "ParcelMediaCommandMessage", "ParcelMediaUpdate" };

        private static void HandleMessage(JsonValue m)
        {
            if (!m.IsObject) return;
            string name = m["name"].AsString();
            if (Array.IndexOf(ParcelMediaMessages, name) >= 0)
            {
                // parcel media runs on the media thread (as parcel music requests go to the parcel music thread)
                CrystalFrost.Runtime.Media.MediaService.OnParcelMediaMessage(m);
                return;
            }
            if (sMessages.Dispatch(m)) return;
            if (sLures.Dispatch(m)) return;
            Log("DEBUG", "Unhandled message " + m["name"].AsString());
        }

        // ---- the library-facing helpers the ported code calls (worker thread) ----

        /// <summary>cf_teleport_op {"op": op, ...args}. Returns the op's serial (1, 2, ...).</summary>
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

        /// <summary>cf_msg_send: a reliable message to the agent's region (gAgent.sendReliableMessage()).</summary>
        public static void SendMessage(string name, JsonValue blocks)
        {
            TeleportNative.Send(JsonValue.Object()
                .Set("name", name).Set("reliable", true).Set("host", "agent").Set("blocks", blocks));
        }

        /// <summary>
        /// send_simple_im / pack_instant_message + sendReliableMessage as the moved code uses them (the library fills
        /// in the agent's name, IM_ONLINE and the rest): op im_reply {to, text, dialog, session}.
        /// </summary>
        public static void ImReply(LLUUID to, string text, int dialog, LLUUID session)
        {
            Op("im_reply", JsonValue.Object()
                .Set("to", to).Set("text", text ?? "").Set("dialog", dialog).Set("session", session));
        }

        /// <summary>LL_INFOS("Teleport") etc.: libcrystalfrost.log with the "Teleport" tag.</summary>
        public static void Log(string level, string text)
        {
            if (level == "DEBUG") return;   // LL_DEBUGS: off unless the library's log level asks (CF-PORT-NEXT)
            Op("log", JsonValue.Object().Set("level", level).Set("text", text));
        }

        /// <summary>cf_teleport_publish_status, when it changed.</summary>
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
