// libcrystalfrost - the media thread ("CrystalFrost Media"). It runs the ported shared-media core: each tick it drains
// the media bridge's events (object / dead / http / mime), reads the bridge snapshot, runs the media data clients'
// timers (LLMediaDataClient's QueueTimer and RetryTimer) and then what Firestorm runs per frame for media, in its order
// (llappviewer.cpp idle(): the idle callbacks - LLViewerMedia::onIdle -> updateMedia - then audio_update_volume's
// "Streaming Media" part, LLViewerMedia::setVolume).
// Hand-overs are lock-free: a ConcurrentQueue of actions in, an immutable published snapshot out. The Unity main thread
// never waits on this thread.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Threading;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>
    /// gSavedSettings as the media code reads it: the bridge snapshot's settings (the names in <see cref="Watched"/>),
    /// with Firestorm's settings.xml defaults when a value is absent, plus the values this code set itself until the
    /// snapshot shows them (set_setting is asynchronous; Firestorm's setBOOL is immediate). Media thread only.
    /// </summary>
    public sealed class MediaSettings
    {
        /// <summary>Every control the ported media code reads, with Firestorm's default.</summary>
        public static readonly IReadOnlyDictionary<string, JsonValue> Defaults = new Dictionary<string, JsonValue>
        {
            // llvovolume.cpp initClass
            { "PrimMediaMasterEnabled", JsonValue.Bool(true) },
            { "PrimMediaRequestQueueDelay", JsonValue.Number(1.0) },
            { "PrimMediaRetryTimerDelay", JsonValue.Number(5.0) },
            { "PrimMediaMaxRetries", JsonValue.Number(4) },
            { "PrimMediaMaxSortedQueueSize", JsonValue.Number(100000) },
            { "PrimMediaMaxRoundRobinQueueSize", JsonValue.Number(100000) },
            { "MediaAutoPlayHuds", JsonValue.Bool(true) },
            // llviewermedia.cpp
            { "AudioStreamingMedia", JsonValue.Bool(true) },
            { "AudioStreamingMusic", JsonValue.Bool(true) },
            { "ParcelMediaAutoPlayEnable", JsonValue.Number(0) },   // app_settings/settings.xml
            { "MediaShowOnOthers", JsonValue.Bool(false) },
            { "MediaShowWithinParcel", JsonValue.Bool(true) },
            { "MediaShowOutsideParcel", JsonValue.Bool(true) },
            { "PluginInstancesTotal", JsonValue.Number(8) },
            { "PluginInstancesNormal", JsonValue.Number(2) },
            { "PluginInstancesLow", JsonValue.Number(4) },
            { "PluginInstancesCPULimit", JsonValue.Number(0.9) },
            { "MediaEnableFilter", JsonValue.Bool(true) },
            { "MediaTentativeAutoPlay", JsonValue.Bool(true) },
            { "MediaPerformanceManagerDebug", JsonValue.Bool(false) },
            { "MediaRollOffMin", JsonValue.Number(40.0) },
            { "MediaRollOffMax", JsonValue.Number(80.0) },
            { "MediaRollOffRate", JsonValue.Number(0.02) },
            { "MediaSoundsEarLocation", JsonValue.Number(0) },
            { "PluginUseReadThread", JsonValue.Bool(false) },
            { "SkinCurrent", JsonValue.String("default") },
            { "CookiesEnabled", JsonValue.Bool(true) },
            { "BrowserJavascriptEnabled", JsonValue.Bool(true) },
            { "BrowserFileAccessFromFileUrls", JsonValue.Bool(true) },
            { "BrowserEnableJSObject", JsonValue.Bool(false) },
            { "BrowserIgnoreSSLCertErrors", JsonValue.Bool(false) },
            { "BrowserProxyEnabled", JsonValue.Bool(false) },
            { "BrowserProxyAddress", JsonValue.String("") },
            { "BrowserProxyPort", JsonValue.Number(3128) },
            { "MediaPluginDebugging", JsonValue.Bool(false) },
            { "PluginAttachDebuggerToPlugins", JsonValue.Bool(false) },
            { "DebugPluginDisableTimeout", JsonValue.Bool(false) },
            // llviewerparcelmedia.cpp (LLViewerParcelMedia.cs)
            { "MediaFilterSinglePrompt", JsonValue.Bool(true) },
            { "PermAllowScriptedMedia", JsonValue.Bool(true) },
            { "TempAllowScriptedMedia", JsonValue.Bool(false) },
            // llvieweraudio.cpp audio_update_volume (the Streaming Media part)
            { "AudioLevelMaster", JsonValue.Number(1.0) },
            { "AudioLevelMedia", JsonValue.Number(0.3) },
            { "MuteAudio", JsonValue.Bool(false) },
            { "MuteMedia", JsonValue.Bool(false) },
            { "MuteWhenMinimized", JsonValue.Bool(false) },
        };

        private readonly Dictionary<string, JsonValue> mOverrides = new Dictionary<string, JsonValue>();
        private JsonValue mSettings = JsonValue.Object();
        // the teleport worker's agent snapshot (cf_agent_snapshot): gWarningSettings and LL_PATH_PER_SL_ACCOUNT, which
        // the media bridge snapshot does not carry (LLViewerParcelMedia reads them)
        private JsonValue mAgent = JsonValue.Object();
        private readonly Dictionary<string, JsonValue> mWarningOverrides = new Dictionary<string, JsonValue>();

        public void SetAgentRoot(JsonValue agent)
        {
            if (agent == null || !agent.IsObject || ReferenceEquals(agent, mAgent)) return;
            mAgent = agent;
            JsonValue warnings = agent["warnings"];
            var done = new List<string>();
            foreach (KeyValuePair<string, JsonValue> kv in mWarningOverrides)
            {
                if (warnings.Has(kv.Key) && warnings[kv.Key].ToString() == kv.Value.ToString()) done.Add(kv.Key);
            }
            foreach (string k in done) mWarningOverrides.Remove(k);
        }

        /// <summary>
        /// gWarningSettings.getBOOL. absent: the value when the agent snapshot does not publish this control
        /// (CF-PORT-NEXT(MEDIA): the agent snapshot publishes only FirstMediaFilter).
        /// </summary>
        public bool getWarningBOOL(string name, bool absent)
        {
            if (mWarningOverrides.TryGetValue(name, out JsonValue v)) return v.AsBool();
            JsonValue warnings = mAgent["warnings"];
            return warnings.Has(name) ? warnings[name].AsBool() : absent;
        }

        /// <summary>gWarningSettings.setBOOL.</summary>
        public void setWarningBOOL(string name, bool value)
        {
            mWarningOverrides[name] = JsonValue.Bool(value);
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value).Set("group", "warning"));
        }

        /// <summary>LL_PATH_PER_SL_ACCOUNT (empty before login).</summary>
        public string PerAccountDir => mAgent["per_account_dir"].AsString() ?? string.Empty;

        public static IEnumerable<string> Watched => Defaults.Keys;

        public void SetRoot(JsonValue snapshot)
        {
            if (snapshot == null || !snapshot.IsObject) return;
            mSettings = snapshot["settings"];
            var done = new List<string>();
            foreach (KeyValuePair<string, JsonValue> kv in mOverrides)
            {
                if (mSettings.Has(kv.Key) && mSettings[kv.Key].ToString() == kv.Value.ToString()) done.Add(kv.Key);
            }
            foreach (string k in done) mOverrides.Remove(k);
        }

        private JsonValue Get(string name)
        {
            if (mOverrides.TryGetValue(name, out JsonValue v)) return v;
            if (mSettings.Has(name) && !mSettings[name].IsNull) return mSettings[name];
            return Defaults.TryGetValue(name, out JsonValue d) ? d : JsonValue.Undefined;
        }

        public bool getBOOL(string name) => Get(name).AsBool();
        public float getF32(string name) => (float)Get(name).AsDouble();
        public int getS32(string name) => Get(name).AsInt();
        public uint getU32(string name) => Get(name).AsUInt();
        public string getString(string name) => Get(name).AsString() ?? "";

        /// <summary>gSavedSettings.setBOOL (asynchronous through the library; read back immediately here).</summary>
        public void setBOOL(string name, bool value)
        {
            mOverrides[name] = JsonValue.Bool(value);
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value));
        }
    }

    /// <summary>The bridge snapshot (cf_media_snapshot) as the media code reads it. Media thread only.</summary>
    public sealed class MediaSnapshot
    {
        public JsonValue Root { get; private set; } = JsonValue.Object();
        public LLUUID AgentId { get; private set; }
        public LLVector3d AgentPosGlobal { get; private set; }
        public LLVector3d CameraPosGlobal { get; private set; }
        public string AgentRegion { get; private set; } = "";

        public void Set(JsonValue root)
        {
            if (root == null || !root.IsObject) return;
            Root = root;
            AgentId = root["agent_id"].AsUUID();
            AgentPosGlobal = root["agent_pos_global"].AsVec3d();
            CameraPosGlobal = root["camera_pos_global"].AsVec3d();
            AgentRegion = root["agent_region"].AsString() ?? "";
        }

        public JsonValue Object(LLUUID id) => Root["objects"][id.ToString()];

        /// <summary>LLViewerRegion::getCapability(name) for the region with this handle ("" before the caps arrive).</summary>
        public string GetCapability(string regionHandle, string name)
        {
            if (string.IsNullOrEmpty(regionHandle)) return "";
            JsonValue r = Root["regions"][regionHandle];
            return r.Has(name) ? r[name].AsString() ?? "" : "";
        }

        // CF-PORT-NEXT(MEDIA): the agent parcel's getObscureMOAP() (LLViewerMediaImpl::isObscured) is not in the bridge
        // snapshot yet; read "agent_parcel_obscure_moap" when the library adds it, else false (never obscured).
        public bool AgentParcelObscureMOAP => Root["agent_parcel_obscure_moap"].AsBool();
        public bool HasAgentParcel => !Root.Has("has_agent_parcel") || Root["has_agent_parcel"].AsBool();
    }

    /// <summary>One media impl as the UI sees it (immutable).</summary>
    public sealed class MediaImplInfo
    {
        public LLUUID MediaId;      // the impl's texture id
        public LLUUID ObjectId;     // the first object showing it (null for UI/parcel media)
        public string Url;          // getCurrentMediaURL()
        public string Title;        // getName()
        public bool Playing;        // isMediaPlaying()
        public bool Paused;
        public bool HasMedia;
        public bool TimeBased;
        public bool Disabled;
        public float Volume;        // getVolume() (the requested volume)
        public bool IsParcelMedia;
        public bool UsedInUI;
        public int Proximity;
        public EPriority Priority;
    }

    /// <summary>What the media thread publishes for the main thread (immutable; swapped whole).</summary>
    public sealed class MediaStateSnapshot
    {
        public IReadOnlyList<MediaImplInfo> Impls = Array.Empty<MediaImplInfo>();
        public bool AnyMediaShowing;
        public bool AnyMediaPlaying;
        public static readonly MediaStateSnapshot Empty = new MediaStateSnapshot();
    }

    public static class MediaService
    {
        private const int TICK_MS = 20;
        private const double PUBLISH_INTERVAL = 0.1; // seconds

        private static Thread sThread;
        private static volatile bool sRun;
        private static readonly AutoResetEvent sWake = new AutoResetEvent(false);
        private static readonly ConcurrentQueue<Action> sQueue = new ConcurrentQueue<Action>();
        private static volatile MediaStateSnapshot sState = MediaStateSnapshot.Empty;
        // the teleport worker's newest agent snapshot (immutable once published)
        private static volatile JsonValue sAgentSnapshot;

        // gViewerWindow->getActive() / gFocusMgr.getAppHasFocus(), set by the Unity client (any thread).
        private static volatile bool sWindowActive = true;
        private static volatile bool sAppHasFocus = true;

        // ---- media thread state ----
        internal static MediaSettings gSavedSettings;
        internal static MediaSnapshot Snapshot;
        private static uint sSnapshotSerial;
        private static double sLastPublish;
        private static double sStartTime;

        public static bool IsRunning => sThread != null && sThread.IsAlive;

        /// <summary>The newest published media state (any thread, never blocks).</summary>
        public static MediaStateSnapshot State => sState;

        public static bool WindowActive => sWindowActive;
        public static bool AppHasFocus => sAppHasFocus;

        /// <summary>The viewer window's activity (minimized = not active) and focus (any thread).</summary>
        public static void SetWindowState(bool active, bool appHasFocus)
        {
            sWindowActive = active;
            sAppHasFocus = appHasFocus;
        }

        public static void Start()
        {
            if (IsRunning) return;
            // The library's faces follow the media (unless the host installed its own sink)
            if (MediaPlugins.FaceSink is NullFaceMediaSink)
            {
                MediaPlugins.FaceSink = new BridgeFaceMediaSink();
            }
            sRun = true;
            sThread = new Thread(Run) { IsBackground = true, Name = "CrystalFrost Media" };
            sThread.Start();
        }

        public static void Stop()
        {
            sRun = false;
            sWake.Set();
        }

        /// <summary>Runs an action on the media thread (any thread; never blocks). UI commands go through here.</summary>
        public static void Post(Action a)
        {
            if (a == null) return;
            sQueue.Enqueue(a);
            sWake.Set();
        }

        /// <summary>The teleport worker's newest agent snapshot (any thread; the media thread reads it each tick).</summary>
        public static void PublishAgentSnapshot(JsonValue root)
        {
            sAgentSnapshot = root;
        }

        /// <summary>
        /// ParcelMediaCommandMessage / ParcelMediaUpdate (template messages, cf_msg_poll's JSON) from the teleport
        /// worker, the generic message API's one consumer: LLViewerParcelMedia's message handlers (any thread).
        /// </summary>
        public static void OnParcelMediaMessage(JsonValue msg)
        {
            if (msg == null || !msg.IsObject) return;
            Post(() =>
            {
                ReadAgentSnapshot();
                switch (msg["name"].AsString())
                {
                    case "ParcelMediaCommandMessage":
                        LLViewerParcelMedia.parcelMediaCommandMessageHandler(msg);
                        break;
                    case "ParcelMediaUpdate":
                        LLViewerParcelMedia.parcelMediaUpdateHandler(msg);
                        break;
                }
            });
        }

        /// <summary>LLViewerParcelMgr's teleport-finished signal -> LLViewerMedia::onTeleportFinished (any thread).</summary>
        public static void OnTeleportFinished() => Post(() => LLViewerMedia.getInstance().onTeleportFinished());

        private static void Run()
        {
            gSavedSettings = new MediaSettings();
            Snapshot = new MediaSnapshot();
            sSnapshotSerial = 0;
            sStartTime = LLMediaDataClient.Now();
            LLMediaDataClient.AudioStreamingMediaEnabled = () => gSavedSettings.getBOOL("AudioStreamingMedia");

            try
            {
                WatchSettings();
                ReadSnapshot();
                bool initialized = false;

                while (sRun)
                {
                    while (sRun && sQueue.TryDequeue(out Action a))
                    {
                        try { a(); }
                        catch (Exception e) { MediaLog.Warn("Media", "Media action threw: " + e); }
                    }
                    if (!sRun) break;

                    // CF-DEVIATION: Firestorm reads these settings once at startup (LLVOVolume::initClass,
                    // LLViewerMedia::initSingleton); here they are read once the first snapshot carrying the watched
                    // settings arrived (or after a second, on Firestorm's defaults).
                    if (!initialized)
                    {
                        ReadSnapshot();
                        if (Snapshot.Root["settings"].Count == 0 && LLMediaDataClient.Now() - sStartTime < 1.0)
                        {
                            sWake.WaitOne(TICK_MS);
                            continue;
                        }
                        initialized = true;
                        LLViewerMedia.getInstance().initSingleton();
                        MediaObjects.initClass();
                    }

                    Tick();
                    sWake.WaitOne(TICK_MS);
                }
            }
            catch (DllNotFoundException e)
            {
                MediaLog.Warn("Media", "libcrystalfrost is not available, shared media is disabled: " + e.Message);
            }
            catch (EntryPointNotFoundException e)
            {
                MediaLog.Warn("Media", "The media bridge is not in this libcrystalfrost, shared media is disabled: " + e.Message);
            }
            catch (Exception e)
            {
                MediaLog.Warn("Media", "Media thread stopped: " + e);
            }
            finally
            {
                try
                {
                    MediaObjects.cleanupClass();
                    LLViewerParcelMedia.ResetInstance();
                    LLViewerMedia.getInstance().shutdown();
                }
                catch (Exception) { }
                LLViewerMedia.ResetInstance();
                MediaHttp.Clear();
                LLMediaDataClient.ClearRetryTimers();
                sState = MediaStateSnapshot.Empty;
            }
        }

        private static void WatchSettings()
        {
            JsonValue names = JsonValue.Array();
            foreach (string n in MediaSettings.Watched) names.Add(JsonValue.String(n));
            MediaNative.Op(JsonValue.Object().Set("op", "watch_settings").Set("names", names));
        }

        private static void ReadSnapshot()
        {
            string json = MediaNative.Snapshot(ref sSnapshotSerial);
            if (json == null) return;
            JsonValue root = JsonValue.Parse(json);
            Snapshot.Set(root);
            gSavedSettings.SetRoot(root);
        }

        private static void ReadAgentSnapshot()
        {
            gSavedSettings.SetAgentRoot(sAgentSnapshot);
        }

        private static void Tick()
        {
            // the bridge's events, in order
            int budget = 512;
            string ev;
            while (budget-- > 0 && (ev = MediaNative.Poll()) != null)
            {
                try { HandleEvent(JsonValue.Parse(ev)); }
                catch (Exception e) { MediaLog.Warn("Media", "Media event threw: " + e); }
            }

            ReadSnapshot();
            ReadAgentSnapshot();

            // llviewerparcelmgr.cpp processParcelProperties -> LLViewerParcelMedia::update(parcel) (the agent parcel
            // changed in the bridge snapshot), then LLViewerParcelMediaAutoPlay's 1 s event timer
            LLViewerParcelMedia.OnSnapshot();
            LLViewerParcelMediaAutoPlay.TickTimer();

            // LLMediaDataClient's timers
            LLMediaDataClient.TickRetryTimers();
            MediaObjects.sObjectMediaClient?.Tick();
            MediaObjects.sObjectMediaNavigateClient?.Tick();

            // gIdleCallbacks: LLViewerMedia::onIdle
            LLViewerMedia.onIdle();

            // what the native LLToolPie / LLViewerMediaFocus read of each media face
            MediaFocusInput.PublishFaceTable();

            // the build tools' media: FSPanelFace's media refresh, LLFloaterMediaSettings::draw
            LLPanelFaceMedia.Tick();

            // llvieweraudio.cpp audio_update_volume(): "Streaming Media"
            audio_update_volume_media();

            double now = LLMediaDataClient.Now();
            if (now - sLastPublish >= PUBLISH_INTERVAL)
            {
                sLastPublish = now;
                PublishState();
            }
        }

        private static void HandleEvent(JsonValue e)
        {
            switch (e["ev"].AsString())
            {
                case "object":
                    MediaObjects.OnObjectEvent(e);
                    break;
                case "dead":
                    MediaObjects.OnDeadEvent(e["id"].AsUUID());
                    break;
                case "http":
                    MediaHttp.OnEvent(e);
                    break;
                case "mime":
                    MediaHttp.OnMimeEvent(e);
                    break;
                case "input":
                    MediaFocusInput.OnInputEvent(e);
                    break;
                // the build tools' media (FSPanelFace's media section, LLFloaterMediaSettings)
                case "selection_media":
                case "media_settings":
                case "sync_media":
                case "send_media_update":
                    LLPanelFaceMedia.OnEvent(e);
                    break;
            }
        }

        // llvieweraudio.cpp audio_update_volume: the parts that feed LLViewerMedia::setVolume.
        private static void audio_update_volume_media()
        {
            float master_volume = gSavedSettings.getF32("AudioLevelMaster");
            bool mute_audio = gSavedSettings.getBOOL("MuteAudio");
            bool mute_when_minimized = gSavedSettings.getBOOL("MuteWhenMinimized");

            if (!sWindowActive && mute_when_minimized)
            {
                mute_audio = true;
            }
            float mute_volume = mute_audio ? 0.0f : 1.0f;

            // Streaming Media
            bool media_muted = gSavedSettings.getBOOL("MuteMedia");
            float media_volume = gSavedSettings.getF32("AudioLevelMedia");
            LLViewerMedia.getInstance().setVolume(media_muted ? 0.0f : (mute_volume * master_volume * media_volume));
        }

        private static void PublishState()
        {
            LLViewerMedia vm = LLViewerMedia.getInstance();
            var list = new List<MediaImplInfo>();
            foreach (LLViewerMediaImpl impl in LLViewerMedia.getPriorityList())
            {
                MediaObject obj = impl.getSomeObject();
                list.Add(new MediaImplInfo
                {
                    MediaId = impl.getMediaTextureID(),
                    ObjectId = obj != null ? obj.getID() : LLUUID.Null,
                    Url = impl.getCurrentMediaURL(),
                    Title = impl.getName(),
                    Playing = impl.isMediaPlaying(),
                    Paused = impl.isMediaPaused(),
                    HasMedia = impl.hasMedia(),
                    TimeBased = impl.isMediaTimeBased(),
                    Disabled = impl.isMediaDisabled(),
                    Volume = impl.getVolume(),
                    IsParcelMedia = impl.isParcelMedia(),
                    UsedInUI = impl.getUsedInUI(),
                    Proximity = impl.getProximity(),
                    Priority = impl.getPriority(),
                });
            }
            sState = new MediaStateSnapshot
            {
                Impls = list,
                AnyMediaShowing = vm.isAnyMediaShowing(),
                AnyMediaPlaying = vm.isAnyMediaPlaying(),
            };
        }
    }
}
