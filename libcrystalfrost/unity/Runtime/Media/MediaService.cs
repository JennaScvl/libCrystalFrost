// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Threading;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public sealed class MediaSettings
    {
        public static readonly IReadOnlyDictionary<string, JsonValue> Defaults = new Dictionary<string, JsonValue>
        {
            { "PrimMediaMasterEnabled", JsonValue.Bool(true) },
            { "PrimMediaRequestQueueDelay", JsonValue.Number(1.0) },
            { "PrimMediaRetryTimerDelay", JsonValue.Number(5.0) },
            { "PrimMediaMaxRetries", JsonValue.Number(4) },
            { "PrimMediaMaxSortedQueueSize", JsonValue.Number(100000) },
            { "PrimMediaMaxRoundRobinQueueSize", JsonValue.Number(100000) },
            { "MediaAutoPlayHuds", JsonValue.Bool(true) },
            { "AudioStreamingMedia", JsonValue.Bool(true) },
            { "AudioStreamingMusic", JsonValue.Bool(true) },
            { "ParcelMediaAutoPlayEnable", JsonValue.Number(0) },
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
            { "MediaFilterSinglePrompt", JsonValue.Bool(true) },
            { "PermAllowScriptedMedia", JsonValue.Bool(true) },
            { "TempAllowScriptedMedia", JsonValue.Bool(false) },
            { "AudioLevelMaster", JsonValue.Number(1.0) },
            { "AudioLevelMedia", JsonValue.Number(0.3) },
            { "MuteAudio", JsonValue.Bool(false) },
            { "MuteMedia", JsonValue.Bool(false) },
            { "MuteWhenMinimized", JsonValue.Bool(false) },
        };

        private readonly Dictionary<string, JsonValue> mOverrides = new Dictionary<string, JsonValue>();
        private JsonValue mSettings = JsonValue.Object();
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

        public bool getWarningBOOL(string name, bool absent)
        {
            if (mWarningOverrides.TryGetValue(name, out JsonValue v)) return v.AsBool();
            JsonValue warnings = mAgent["warnings"];
            return warnings.Has(name) ? warnings[name].AsBool() : absent;
        }

        public void setWarningBOOL(string name, bool value)
        {
            mWarningOverrides[name] = JsonValue.Bool(value);
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value).Set("group", "warning"));
        }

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

        public void setBOOL(string name, bool value)
        {
            mOverrides[name] = JsonValue.Bool(value);
            TeleportService.Op("set_setting", JsonValue.Object().Set("name", name).Set("value", value));
        }
    }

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

        public string GetCapability(string regionHandle, string name)
        {
            if (string.IsNullOrEmpty(regionHandle)) return "";
            JsonValue r = Root["regions"][regionHandle];
            return r.Has(name) ? r[name].AsString() ?? "" : "";
        }

        public bool AgentParcelObscureMOAP => Root["agent_parcel_obscure_moap"].AsBool();
        public bool HasAgentParcel => !Root.Has("has_agent_parcel") || Root["has_agent_parcel"].AsBool();
    }

    public sealed class MediaImplInfo
    {
        public LLUUID MediaId;
        public LLUUID ObjectId;
        public string Url;
        public string Title;
        public bool Playing;
        public bool Paused;
        public bool HasMedia;
        public bool TimeBased;
        public bool Disabled;
        public float Volume;
        public bool IsParcelMedia;
        public bool UsedInUI;
        public int Proximity;
        public EPriority Priority;
    }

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
        private static volatile JsonValue sAgentSnapshot;

        private static volatile bool sWindowActive = true;
        private static volatile bool sAppHasFocus = true;

        internal static MediaSettings gSavedSettings;
        internal static MediaSnapshot Snapshot;
        private static uint sSnapshotSerial;
        private static double sLastPublish;
        private static double sStartTime;

        public static bool IsRunning => sThread != null && sThread.IsAlive;

        public static MediaStateSnapshot State => sState;

        public static bool WindowActive => sWindowActive;
        public static bool AppHasFocus => sAppHasFocus;

        public static void SetWindowState(bool active, bool appHasFocus)
        {
            sWindowActive = active;
            sAppHasFocus = appHasFocus;
        }

        public static void Start()
        {
            if (IsRunning) return;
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

        public static void Post(Action a)
        {
            if (a == null) return;
            sQueue.Enqueue(a);
            sWake.Set();
        }

        public static void PublishAgentSnapshot(JsonValue root)
        {
            sAgentSnapshot = root;
        }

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
            int budget = 512;
            string ev;
            while (budget-- > 0 && (ev = MediaNative.Poll()) != null)
            {
                try { HandleEvent(JsonValue.Parse(ev)); }
                catch (Exception e) { MediaLog.Warn("Media", "Media event threw: " + e); }
            }

            ReadSnapshot();
            ReadAgentSnapshot();

            LLViewerParcelMedia.OnSnapshot();
            LLViewerParcelMediaAutoPlay.TickTimer();

            LLMediaDataClient.TickRetryTimers();
            MediaObjects.sObjectMediaClient?.Tick();
            MediaObjects.sObjectMediaNavigateClient?.Tick();

            LLViewerMedia.onIdle();

            MediaFocusInput.PublishFaceTable();

            LLPanelFaceMedia.Tick();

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
                case "selection_media":
                case "media_settings":
                case "sync_media":
                case "send_media_update":
                    LLPanelFaceMedia.OnEvent(e);
                    break;
            }
        }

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
