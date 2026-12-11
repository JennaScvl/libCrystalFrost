// libcrystalfrost - the parcel music thread ("CrystalFrost Parcel Music"). It owns the FMOD Core system (created
// with FMOD_INIT_THREAD_UNSAFE, so every FMOD call happens here) and runs the ported parcel music code: the requests
// the teleport worker hands over (parcel_music, stream_toggle, audio_teleport_*), the notification answers, then each
// loop what Firestorm runs per frame, in its order (llappviewer.cpp idle(): the idle callbacks - LLViewerAudio::
// onIdleUpdate, LLViewerMedia::updateMedia's music part - then audio_update_volume(false), then gAudiop->idle()).
// Hand-overs are lock-free: a ConcurrentQueue of actions and a volatile reference to the latest agent snapshot
// (published by the teleport worker, the only reader of cf_agent_snapshot).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Threading;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Audio
{
    /// <summary>
    /// gSavedSettings / gWarningSettings as the parcel music code reads them: the agent snapshot, plus the values this
    /// code set itself until the snapshot shows them (set_setting is asynchronous; Firestorm's setBOOL is immediate).
    /// </summary>
    internal sealed class AudioSettings
    {
        private readonly Dictionary<string, JsonValue> mOverrides = new Dictionary<string, JsonValue>();
        public JsonValue Root { get; private set; } = JsonValue.Object();

        public void SetRoot(JsonValue root)
        {
            if (root == null || !root.IsObject || ReferenceEquals(root, Root)) return;
            Root = root;
            var done = new List<string>();
            foreach (KeyValuePair<string, JsonValue> kv in mOverrides)
            {
                if (Raw(kv.Key).ToString() == kv.Value.ToString()) done.Add(kv.Key);
            }
            foreach (string k in done) mOverrides.Remove(k);
        }

        private JsonValue Raw(string key) =>
            key.StartsWith("warning:", StringComparison.Ordinal)
                ? Root["warnings"][key.Substring(8)]
                : Root["settings"][key];

        private bool Has(string key) =>
            mOverrides.ContainsKey(key) ||
            (key.StartsWith("warning:", StringComparison.Ordinal)
                ? Root["warnings"].Has(key.Substring(8))
                : Root["settings"].Has(key));

        private JsonValue Get(string key) => mOverrides.TryGetValue(key, out JsonValue v) ? v : Raw(key);

        public bool getBOOL(string name, bool fallback = false) => Has(name) ? Get(name).AsBool() : fallback;
        public float getF32(string name, float fallback = 0f) => Has(name) ? (float)Get(name).AsDouble() : fallback;
        public int getS32(string name, int fallback = 0) => Has(name) ? Get(name).AsInt() : fallback;
        public uint getU32(string name, uint fallback = 0) => Has(name) ? Get(name).AsUInt() : fallback;

        /// <summary>gWarningSettings.getBOOL (a missing control reads true: the first-use dialogs default to on).</summary>
        public bool getWarningBOOL(string name) => getBOOL("warning:" + name, true);

        /// <summary>gSavedSettings.setBOOL.</summary>
        public void setBOOL(string name, bool value)
        {
            mOverrides[name] = JsonValue.Bool(value);
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value));
        }

        /// <summary>gWarningSettings.setBOOL.</summary>
        public void setWarningBOOL(string name, bool value)
        {
            mOverrides["warning:" + name] = JsonValue.Bool(value);
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value).Set("group", "warning"));
        }

        public bool LoggedIn => Root["logged_in"].AsBool();
        public bool StartupStarted => Root["startup_started"].AsBool();
        public bool ProgressVisible => Root["progress_visible"].AsBool();
        public bool HasAgentParcel => Root["has_agent_parcel"].AsBool();
        /// <summary>LLViewerMedia::getParcelAudioURL() (the agent parcel's getMusicURL()).</summary>
        public string ParcelMusicURL => Root["parcel_music_url"].AsString() ?? string.Empty;
        public string UserSettingsDir => Root["user_settings_dir"].AsString() ?? string.Empty;
        /// <summary>LL_PATH_PER_SL_ACCOUNT (empty before login).</summary>
        public string PerAccountDir => Root["per_account_dir"].AsString() ?? string.Empty;
    }

    internal static class ParcelMusicService
    {
        private static Thread sThread;
        private static volatile bool sRun;
        private static readonly AutoResetEvent sWake = new AutoResetEvent(false);
        private static readonly ConcurrentQueue<Action> sQueue = new ConcurrentQueue<Action>();
        private static volatile JsonValue sLatestSnapshot;

        // ---- the ported singletons (parcel music thread only) ----
        internal static LLAudioEngine gAudiop;
        internal static AudioSettings gSavedSettings;
        internal static LLViewerAudio ViewerAudio;
        internal static LLViewerParcelMedia ParcelMedia;
        internal static LLViewerParcelMgrMusic ParcelMgr;
        internal static LLViewerMediaMusic ViewerMedia;
        internal static LLStatusBarStream StatusBar;
        internal static StreamTitleDisplay TitleDisplay;
        internal static FSStreamTitleManager StreamTitles;

        private static bool sLastPlaying;
        private static bool sMusicStateSent;

        public static bool IsRunning => sThread != null && sThread.IsAlive;

        public static void Start()
        {
            if (IsRunning) return;
            sRun = true;
            sThread = new Thread(Run) { IsBackground = true, Name = "CrystalFrost Parcel Music" };
            sThread.Start();
        }

        public static void Stop()
        {
            sRun = false;
            sWake.Set();
        }

        /// <summary>Runs an action on the parcel music thread (any thread; never blocks).</summary>
        public static void Post(Action a)
        {
            if (a == null) return;
            sQueue.Enqueue(a);
            sWake.Set();
        }

        /// <summary>The teleport worker's newest agent snapshot (immutable once published).</summary>
        public static void PublishSnapshot(JsonValue root)
        {
            sLatestSnapshot = root;
            sWake.Set();
        }

        /// <summary>A parcel music request from the library, with the snapshot it was made in.</summary>
        public static void Request(JsonValue r, JsonValue snapshot)
        {
            Post(() =>
            {
                ApplySnapshot(snapshot);
                HandleRequest(r);
            });
        }

        private static void Run()
        {
            gSavedSettings = new AudioSettings();
            NewSession();
            try
            {
                gAudiop = LLAudioEngine.Create(gSavedSettings.getU32("FMODResampleMethod", 0));
                if (gAudiop == null) AudioLog.Warn("FMOD failed to initialize: parcel music is disabled");
            }
            catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException || e is BadImageFormatException)
            {
                gAudiop = null;
                AudioLog.Warn("FMOD (fmodstudio) is not available, parcel music is disabled: " + e.Message);
            }
            catch (Exception e)
            {
                gAudiop = null;
                AudioLog.Warn("FMOD init failed, parcel music is disabled: " + e);
            }
            AttachStreamTitles();

            bool wasLoggedIn = false;
            try
            {
                while (sRun)
                {
                    ApplySnapshot(sLatestSnapshot);
                    bool loggedIn = gSavedSettings.LoggedIn;
                    if (wasLoggedIn && !loggedIn) OnLogout();
                    wasLoggedIn = loggedIn;

                    while (sRun && sQueue.TryDequeue(out Action a))
                    {
                        try { a(); }
                        catch (Exception e) { AudioLog.Warn("Parcel music action threw: " + e); }
                    }
                    if (!sRun) break;

                    // the idle callbacks (llappviewer.cpp gIdleCallbacks.callFunctions())
                    ViewerAudio.IdleCallback();
                    ViewerMedia.updateMediaMusic();

                    // llappviewer.cpp idle()'s "audio update" block
                    if (gAudiop != null)
                    {
                        LLViewerAudio.audio_update_volume(false);
                        gAudiop.idle();
                    }

                    PublishState();
                    sWake.WaitOne(10);
                }
            }
            catch (Exception e)
            {
                AudioLog.Warn("Parcel music thread stopped: " + e);
            }
            finally
            {
                try
                {
                    gAudiop?.shutdown();
                }
                catch (Exception) { }
                gAudiop = null;
                ParcelMusicState.PublishStream(false, string.Empty);
            }
        }

        private static void ApplySnapshot(JsonValue root)
        {
            if (root != null) gSavedSettings.SetRoot(root);
        }

        private static void NewSession()
        {
            ViewerAudio = new LLViewerAudio();
            ParcelMedia = new LLViewerParcelMedia();
            ParcelMgr = new LLViewerParcelMgrMusic();
            ViewerMedia = new LLViewerMediaMusic();
            StatusBar = new LLStatusBarStream();
        }

        // llstartup.cpp multimediaInit(): StreamTitleDisplay::instance(); FSStreamTitleManager::instance();
        // CF-DEVIATION: attached when the audio engine is made rather than at STATE multimedia init; no stream
        // (and so no metadata) can play before login either way.
        private static void AttachStreamTitles()
        {
            TitleDisplay = new StreamTitleDisplay();
            StreamTitles = new FSStreamTitleManager();
            TitleDisplay.initSingleton();
            StreamTitles.initSingleton();
        }

        // CF-DEVIATION: Firestorm exits on logout; a new session here starts clean: the stream stops and the
        // parcel music singletons (fade state, media filter state, the status bar's stream flag) are new.
        private static void OnLogout()
        {
            if (gAudiop != null)
            {
                gAudiop.startInternetStream(string.Empty);
                gAudiop.stopInternetStream();
            }
            NewSession();
        }

        private static void HandleRequest(JsonValue r)
        {
            if (r == null || !r.IsObject) return;
            switch (r["op"].AsString())
            {
                case "parcel_music":
                    ParcelMgr.processParcelPropertiesMusic(
                        r["has_parcel"].AsBool(), r["agent_parcel_update"].AsBool(), r["music_url"].AsString() ?? string.Empty,
                        r["local_id"].AsInt(), r["has_region"].AsBool(), r["region_id"].AsUUID());
                    break;
                case "stream_toggle":
                    StatusBar.toggleStream(r["enable"].AsBool());
                    break;
                case "audio_teleport_started":
                    ViewerAudio.onTeleportStarted();
                    break;
                case "audio_teleport_finished":
                    ViewerAudio.onTeleportFinished(r["local"].AsBool());
                    break;
                case "audio_teleport_failed":
                    ViewerAudio.onTeleportFailed();
                    break;
            }
        }

        private static void PublishState()
        {
            bool playing = gAudiop != null
                && gAudiop.isInternetStreamPlaying() == LLAudioEngine.LLAudioPlayState.AUDIO_PLAYING;
            ParcelMusicState.PublishStream(playing, gAudiop != null ? gAudiop.getInternetStreamURL() : string.Empty);
            if (!sMusicStateSent || playing != sLastPlaying)
            {
                sMusicStateSent = true;
                sLastPlaying = playing;
                TeleportService.Op("music_state", JsonValue.Object().Set("playing", playing));
            }
        }

        // ---- helpers the ported code calls ----

        /// <summary>
        /// LLNotificationsUtil::add(name, args, payload, functor). ClientNotifications is the teleport worker's, so
        /// the window is added there; the user's answer comes back to this thread.
        /// </summary>
        public static void AddNotification(string name, JsonValue args, Action<NotificationResponse> functor = null)
        {
            TeleportService.Post(() => ClientNotifications.Add(name, args ?? JsonValue.Object(), null,
                functor == null ? (Action<JsonValue, NotificationResponse>)null
                    : (payload, response) => Post(() => functor(response))));
        }

        /// <summary>FSCommon::report_to_nearby_chat(LLTrans::getString(key, args)).</summary>
        public static void ReportToNearbyChat(string key, JsonValue args)
        {
            TeleportService.Op("report_nearby_chat", JsonValue.Object().Set("key", key).Set("args", args ?? JsonValue.Object()));
        }
    }
}
