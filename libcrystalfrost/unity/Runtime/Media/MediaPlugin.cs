// libcrystalfrost - the media plugin seam: what LLViewerMediaImpl talks to in place of LLPluginClassMedia
// (indra/llplugin/llpluginclassmedia.h, llpluginclassmediaowner.h).
//
// CF-DEVIATION: Firestorm runs each media source as an SLPlugin child process driven by LLPluginClassMedia on the
// viewer's main thread. Here the real engines (a shared CEF for web, LibVLC for video) live in the closed Unity client
// on the Unity main thread, while LLViewerMedia runs on the media worker. So LLPluginClassMedia is split in two:
//  - MediaPluginProxy (IMediaPlugin) is the worker-side half LLViewerMediaImpl owns: every command it sends goes onto
//    a lock-free queue, and every read returns the newest state the host published (never blocks).
//  - IMediaPluginHost (the Unity client) creates/destroys the real plugin; it drains the commands through the
//    request's MediaPluginChannel, publishes MediaPluginState and posts MediaPluginEvents back. The worker dispatches
//    the events from MediaPluginProxy.idle() exactly where LLPluginClassMedia::idle() would have called the owner's
//    handleMediaEvent.
// Face binding (LLViewerMediaTexture::addMediaToFace / removeMediaFromFace / setPlaying) goes to IFaceMediaSink.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Threading;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>LLPluginClassMediaOwner::EMediaEvent (same order).</summary>
    public enum EMediaEvent
    {
        MEDIA_EVENT_CONTENT_UPDATED,        // contents/dirty rect have updated
        MEDIA_EVENT_TIME_DURATION_UPDATED,  // current time and/or duration have updated
        MEDIA_EVENT_SIZE_CHANGED,           // media size has changed
        MEDIA_EVENT_CURSOR_CHANGED,         // plugin has requested a cursor change

        MEDIA_EVENT_NAVIGATE_BEGIN,         // browser has begun navigation
        MEDIA_EVENT_NAVIGATE_COMPLETE,      // browser has finished navigation
        MEDIA_EVENT_PROGRESS_UPDATED,       // browser has updated loading progress
        MEDIA_EVENT_STATUS_TEXT_CHANGED,    // browser has updated the status text
        MEDIA_EVENT_NAME_CHANGED,           // browser has updated the name of the media (typically <title> tag)
        MEDIA_EVENT_LOCATION_CHANGED,       // browser location (URL) has changed (maybe due to internal navagation/frames/etc)
        MEDIA_EVENT_NAVIGATE_ERROR_PAGE,    // browser navigated to a page that resulted in an HTTP error
        MEDIA_EVENT_CLICK_LINK_HREF,        // I'm not entirely sure what the semantics of these two are
        MEDIA_EVENT_CLICK_LINK_NOFOLLOW,
        MEDIA_EVENT_CLOSE_REQUEST,          // The plugin requested its window be closed (currently hooked up to javascript window.close in webkit)
        MEDIA_EVENT_PICK_FILE_REQUEST,      // The plugin wants the user to pick a file
        MEDIA_EVENT_GEOMETRY_CHANGE,        // The plugin requested its window geometry be changed (per the javascript window interface)

        MEDIA_EVENT_PLUGIN_FAILED_LAUNCH,   // The plugin failed to launch
        MEDIA_EVENT_PLUGIN_FAILED,          // The plugin died unexpectedly

        MEDIA_EVENT_AUTH_REQUEST,           // The plugin wants to display an auth dialog

        MEDIA_EVENT_FILE_DOWNLOAD,          // the plugin wants to download a file

        MEDIA_EVENT_DEBUG_MESSAGE,          // plugin sending back debug information for host to process

        MEDIA_EVENT_LINK_HOVERED            // Got a "link hovered" event from the plugin
    }

    /// <summary>LLPluginClassMediaOwner::EMediaStatus.</summary>
    public enum EMediaStatus
    {
        MEDIA_NONE,         // Uninitialized -- no useful state
        MEDIA_LOADING,      // loading or navigating
        MEDIA_LOADED,       // navigation/preroll complete
        MEDIA_ERROR,        // navigation/preroll failed
        MEDIA_PLAYING,      // playing (only for time-based media)
        MEDIA_PAUSED,       // paused (only for time-based media)
        MEDIA_DONE          // finished playing (only for time-based media)
    }

    /// <summary>LLPluginClassMedia::EPriority (the ordering matters: updateMedia compares them).</summary>
    public enum EPriority
    {
        PRIORITY_UNLOADED,  // media plugin isn't even loaded.
        PRIORITY_STOPPED,   // media is not playing, shouldn't need to update at all.
        PRIORITY_HIDDEN,    // media is not being displayed or is out of view, don't need to do graphic updates, but may still update audio, playhead, etc.
        PRIORITY_SLIDESHOW, // media is in the far distance, updates very infrequently
        PRIORITY_LOW,       // media is in the distance, may be rendered at reduced size
        PRIORITY_NORMAL,    // normal (default) priority
        PRIORITY_HIGH       // media has user focus and/or is taking up most of the screen
    }

    /// <summary>LLPluginClassMedia::EMouseEventType.</summary>
    public enum EMouseEventType
    {
        MOUSE_EVENT_DOWN,
        MOUSE_EVENT_UP,
        MOUSE_EVENT_MOVE,
        MOUSE_EVENT_DOUBLE_CLICK
    }

    /// <summary>LLPluginClassMedia::EKeyEventType.</summary>
    public enum EKeyEventType
    {
        KEY_EVENT_DOWN,
        KEY_EVENT_UP,
        KEY_EVENT_REPEAT
    }

    /// <summary>What to create: LLViewerMediaImpl::newSourceFromMediaType's inputs, resolved.</summary>
    public sealed class MediaPluginRequest
    {
        private static long sNextId;

        /// <summary>Unique per created plugin (never reused).</summary>
        public long Id { get; } = Interlocked.Increment(ref sNextId);
        /// <summary>LLMIMETypes::implType(mime): "media_plugin_cef" (web) or "media_plugin_libvlc" (video/audio).</summary>
        public string PluginType;
        public string MimeType;
        /// <summary>The impl's media texture id (mTextureId = the media entry's MediaID): faces show this texture.</summary>
        public LLUUID TextureId;
        public int Width;
        public int Height;
        public double ZoomFactor = 1.0;
        public string Target = "";
        public bool CleanBrowser;

        // The browser settings newSourceFromMediaType / initializePlugin pass on create (the gSavedSettings values).
        public bool CookiesEnabled;
        public bool JavascriptEnabled;
        public bool WebSecurityDisabled;
        public bool FileAccessFromFileUrls;
        public bool PluginsEnabled = true;
        public bool MediaPluginDebugging;
        public string UserAgent = "";
        public bool ProxyEnabled;
        public string ProxyHost = "";
        public int ProxyPort;
        public bool DisableTimeout;
        public bool IgnoreSslCertErrors;
        public bool Loop;
        public bool AutoScale;
        public bool Focus;
        public LLColor4 BackgroundColor = new LLColor4(1f, 1f, 1f, 1f);
        public bool ClearCacheOnCreate;

        /// <summary>The host's end of the queues.</summary>
        public MediaPluginChannel Channel;
    }

    /// <summary>A tiny colour (LLColor4) for the plugin background.</summary>
    public struct LLColor4
    {
        public float R, G, B, A;
        public LLColor4(float r, float g, float b, float a) { R = r; G = g; B = b; A = a; }
        public static readonly LLColor4 white = new LLColor4(1f, 1f, 1f, 1f);
    }

    /// <summary>The kinds of command the worker sends (each LLPluginClassMedia method LLViewerMediaImpl calls).</summary>
    public enum MediaPluginOp
    {
        LoadURI,                 // S = uri
        SetSize,                 // I0 = width, I1 = height
        SetAutoScale,            // B
        SetLoop,                 // B
        MouseEvent,              // I0 = EMouseEventType, I1 = button, I2 = x, I3 = y, U = mask (texture pixels)
        ScrollEvent,             // I0 = x, I1 = y, I2 = scroll_x, I3 = scroll_y, U = mask
        KeyEvent,                // I0 = EKeyEventType, I1 = key, U = mask, Json = native key data
        TextInput,               // S = utf8 text, U = mask, Json = native key data
        Focus,                   // B
        Start,                   // D = rate (1.0)
        Stop,
        Pause,
        Seek,                    // D = time
        SetVolume,               // D = volume
        BrowseBack,
        BrowseForward,
        BrowseStop,
        BrowseReload,            // B = ignore cache
        ExecuteJavaScript,       // S = code
        SetPageZoomFactor,       // D
        SetBackgroundColor,      // Color
        SetPriority,             // I0 = EPriority
        SetLowPrioritySizeLimit, // I0
        ClearCache,
        ClearCookies,
        CookiesEnabled,          // B
        ProxySetup,              // B = enable, S = host, I0 = port
        SetBrowserUserAgent,     // S
        ProxyWindowOpened,       // S = target, S2 = uuid
        ProxyWindowClosed,       // S = uuid
        SendAuthResponse,        // B = ok, S = username, S2 = password
        SendPickFileResponse,    // Json = array of file names
        Undo, Redo, Cut, Copy, Paste, DoDelete, SelectAll,
        JsEnableObject,          // B
        JsAgentLocationEvent,    // D, D2, D3
        JsAgentGlobalLocationEvent, // D, D2, D3
        JsAgentOrientationEvent, // D
        JsAgentRegionEvent,      // S
        JsAgentLanguageEvent,    // S
        JsAgentMaturityEvent,    // S
        IgnoreSslCertErrors,     // B
        AddCertificateFilePath,  // S
        InjectOpenIDCookie,
    }

    /// <summary>One queued command.</summary>
    public struct MediaPluginCommand
    {
        public MediaPluginOp Op;
        public string S, S2;
        public int I0, I1, I2, I3;
        public uint U;
        public double D, D2, D3;
        public bool B;
        public LLColor4 Color;
        public Teleport.JsonValue Json;
    }

    /// <summary>
    /// The state the host publishes for a plugin (immutable once published; the host swaps a new one in). These are the
    /// LLPluginClassMedia getters LLViewerMediaImpl and the UI read.
    /// </summary>
    public sealed class MediaPluginState
    {
        public bool PluginExited;
        public bool TextureValid;
        public EMediaStatus Status;
        public double CurrentTime;
        public double Duration;
        public double CurrentRate;
        public bool SupportsMediaTime;    // pluginSupportsMediaTime (video)
        public bool SupportsMediaBrowser; // pluginSupportsMediaBrowser (web)
        public int TextureWidth, TextureHeight; // getTextureWidth/Height
        public int Width, Height;               // getWidth/Height (the part of the texture in use)
        public int FullWidth, FullHeight;       // getFullWidth/Height (natural size)
        public int TextureDepth = 4;
        public bool HistoryBackAvailable, HistoryForwardAvailable;
        public string Location = "";
        public string NavigateURI = "";
        public int NavigateResultCode;
        public string NavigateResultString = "";
        public string MediaName = "";
        public string StatusText = "";
        public int Progress;
        public double CPUUsage;
        public bool CanUndo, CanRedo, CanCut, CanCopy, CanPaste, CanDoDelete, CanSelectAll;

        public static readonly MediaPluginState Empty = new MediaPluginState();
    }

    /// <summary>An event from the plugin, with the data LLPluginClassMedia would have stored before notifying.</summary>
    public sealed class MediaPluginEvent
    {
        public EMediaEvent Event;
        /// <summary>The state as of this event (optional; when set it is published before the event is dispatched).</summary>
        public MediaPluginState State;
        public string ClickURL = "";
        public string ClickTarget = "";
        public string ClickNavType = "";
        public string ClickUUID = "";
        public string CursorName = "";
        public string AuthURL = "";
        public string AuthRealm = "";
        public string FileDownloadFilename = "";
        public bool IsMultipleFilePick;
        public string HoverText = "";
        public string HoverLink = "";
        public string DebugMessageText = "";
        public string DebugMessageLevel = "";
        public int GeometryX, GeometryY, GeometryWidth, GeometryHeight;
        public string Location;    // optional overrides of the state's values for this event
        public string NavigateURI;
    }

    /// <summary>The host's end of one plugin's queues (any thread; lock-free).</summary>
    public sealed class MediaPluginChannel
    {
        internal readonly ConcurrentQueue<MediaPluginCommand> Commands = new ConcurrentQueue<MediaPluginCommand>();
        internal readonly ConcurrentQueue<MediaPluginEvent> Events = new ConcurrentQueue<MediaPluginEvent>();
        internal volatile MediaPluginState State = MediaPluginState.Empty;
        internal volatile bool Destroyed;

        /// <summary>The next command for the real plugin (host thread).</summary>
        public bool TryDequeueCommand(out MediaPluginCommand command) => Commands.TryDequeue(out command);

        /// <summary>Publish the plugin's newest state (host thread; the object must not change afterwards).</summary>
        public void PublishState(MediaPluginState state)
        {
            if (state != null) State = state;
        }

        /// <summary>An event for LLViewerMediaImpl::handleMediaEvent (host thread).</summary>
        public void PostEvent(MediaPluginEvent ev)
        {
            if (ev != null && !Destroyed) Events.Enqueue(ev);
        }

        /// <summary>True once the worker destroyed the plugin (the host can drop it).</summary>
        public bool IsDestroyed => Destroyed;
    }

    /// <summary>
    /// The worker-side plugin LLViewerMediaImpl drives (LLPluginClassMedia's methods). Worker thread only.
    /// </summary>
    public interface IMediaPlugin
    {
        MediaPluginRequest Request { get; }

        // ---- commands ----
        void loadURI(string uri);
        void setSize(int width, int height);
        void setAutoScale(bool auto_scale);
        void setLoop(bool loop);
        void mouseEvent(EMouseEventType type, int button, int x, int y, uint modifiers);
        void scrollEvent(int x, int y, int clicks_x, int clicks_y, uint modifiers);
        bool keyEvent(EKeyEventType type, int key_code, uint modifiers, Teleport.JsonValue native_key_data);
        void textInput(string text, uint modifiers, Teleport.JsonValue native_key_data);
        void focus(bool focused);
        void start(float rate = 1.0f);
        void stop();
        void pause();
        void seek(float time);
        void setVolume(float volume);
        void browse_back();
        void browse_forward();
        void browse_stop();
        void browse_reload(bool ignore_cache = false);
        void executeJavaScript(string code);
        void set_page_zoom_factor(double factor);
        void setBackgroundColor(LLColor4 color);
        void setPriority(EPriority priority);
        void setLowPrioritySizeLimit(int size);
        void clear_cache();
        void clear_cookies();
        void cookies_enabled(bool enable);
        void proxy_setup(bool enable, string host, int port);
        void setBrowserUserAgent(string user_agent);
        void proxyWindowOpened(string target, string uuid);
        void proxyWindowClosed(string uuid);
        void sendAuthResponse(bool ok, string username, string password);
        void sendPickFileResponse(IReadOnlyList<string> files);
        void undo(); void redo(); void cut(); void copy(); void paste(); void doDelete(); void selectAll();
        void jsEnableObject(bool enable);
        void jsAgentLocationEvent(double x, double y, double z);
        void jsAgentGlobalLocationEvent(double x, double y, double z);
        void jsAgentOrientationEvent(double angle);
        void jsAgentRegionEvent(string region_name);
        void jsAgentLanguageEvent(string language);
        void jsAgentMaturityEvent(string maturity);
        void ignore_ssl_cert_errors(bool ignore);
        void addCertificateFilePath(string path);
        void injectOpenIDCookie();

        /// <summary>LLPluginClassMedia::idle(): dispatches the host's events to the owner.</summary>
        void idle();

        // ---- state (the newest the host published) ----
        bool isPluginExited();
        bool textureValid();
        EMediaStatus getStatus();
        double getCurrentTime();
        double getDuration();
        bool pluginSupportsMediaTime();
        bool pluginSupportsMediaBrowser();
        int getTextureWidth();
        int getTextureHeight();
        int getTextureDepth();
        int getWidth();
        int getHeight();
        int getFullWidth();
        int getFullHeight();
        int getSetWidth();
        int getSetHeight();
        double getZoomFactor();
        bool getHistoryBackAvailable();
        bool getHistoryForwardAvailable();
        string getLocation();
        string getNavigateURI();
        string getMediaName();
        string getStatusText();
        int getProgressPercent();
        double getCPUUsage();
        bool canUndo(); bool canRedo(); bool canCut(); bool canCopy(); bool canPaste(); bool canDoDelete(); bool canSelectAll();

        // ---- the current event's data (valid while handleMediaEvent runs) ----
        string getClickURL();
        string getClickTarget();
        string getClickNavType();
        string getClickUUID();
        string getCursorName();
        string getAuthURL();
        string getAuthRealm();
        string getFileDownloadFilename();
        bool getIsMultipleFilePick();
        int getGeometryX(); int getGeometryY(); int getGeometryWidth(); int getGeometryHeight();
        string getHoverText(); string getHoverLink();
    }

    /// <summary>LLPluginClassMediaOwner: receives the dispatched events (LLViewerMediaImpl).</summary>
    public interface IMediaPluginOwner
    {
        void handleMediaEvent(IMediaPlugin plugin, EMediaEvent ev);
    }

    /// <summary>
    /// Implemented by the Unity client. Both calls come from the media worker and must not block: queue the work for
    /// the main thread. The plugin's commands, state and events go through request.Channel.
    /// </summary>
    public interface IMediaPluginHost
    {
        /// <summary>Make a plugin of request.PluginType rendering into texture request.TextureId.</summary>
        void Create(MediaPluginRequest request);
        /// <summary>Tear down the plugin made for this request (LLPluginClassMedia's destruction).</summary>
        void Destroy(MediaPluginRequest request);
    }

    /// <summary>
    /// Where media shows on faces (LLViewerMediaTexture::addMediaToFace / removeMediaFromFace / setPlaying). Called on
    /// the media worker; implementations must not block.
    /// </summary>
    public interface IFaceMediaSink
    {
        void SetFaceMedia(LLUUID objectId, int face, LLUUID textureId);
        void ClearFaceMedia(LLUUID objectId, int face, LLUUID textureId);
        /// <summary>LLViewerMediaTexture::setPlaying: faces bound to this texture show media only while it plays.</summary>
        void SetMediaPlaying(LLUUID textureId, bool playing);
    }

    /// <summary>The default host: no plugins, so every create "fails to launch" quietly (the runtime works headless).</summary>
    public sealed class NullMediaPluginHost : IMediaPluginHost
    {
        public void Create(MediaPluginRequest request)
        {
            request.Channel?.PostEvent(new MediaPluginEvent { Event = EMediaEvent.MEDIA_EVENT_PLUGIN_FAILED_LAUNCH });
        }

        public void Destroy(MediaPluginRequest request)
        {
        }
    }

    public sealed class NullFaceMediaSink : IFaceMediaSink
    {
        public void SetFaceMedia(LLUUID objectId, int face, LLUUID textureId) { }
        public void ClearFaceMedia(LLUUID objectId, int face, LLUUID textureId) { }
        public void SetMediaPlaying(LLUUID textureId, bool playing) { }
    }

    /// <summary>The installed host and sink (set them before MediaService.Start; any thread).</summary>
    public static class MediaPlugins
    {
        private static volatile IMediaPluginHost sHost = new NullMediaPluginHost();
        private static volatile IFaceMediaSink sFaceSink = new NullFaceMediaSink();

        public static IMediaPluginHost Host
        {
            get => sHost;
            set => sHost = value ?? new NullMediaPluginHost();
        }

        public static IFaceMediaSink FaceSink
        {
            get => sFaceSink;
            set => sFaceSink = value ?? new NullFaceMediaSink();
        }

        /// <summary>
        /// Raised on the media worker when a media texture id gets a plugin (pluginId != 0) or loses it (0), so the host
        /// can map texture id -> plugin texture. Handlers must not block.
        /// </summary>
        public static event Action<LLUUID, long> TexturePluginChanged;

        internal static void RaiseTexturePluginChanged(LLUUID textureId, long pluginId)
        {
            try { TexturePluginChanged?.Invoke(textureId, pluginId); }
            catch (Exception e) { MediaLog.Warn("Media", "TexturePluginChanged handler threw: " + e); }
        }
    }

    /// <summary>The worker-side proxy (LLPluginClassMedia in place). Worker thread only.</summary>
    public sealed class MediaPluginProxy : IMediaPlugin
    {
        private readonly MediaPluginChannel mChannel;
        private IMediaPluginOwner mOwner;
        private MediaPluginEvent mCurrentEvent = new MediaPluginEvent();
        private int mSetWidth, mSetHeight;
        private double mZoomFactor;
        private bool mDeleted;

        /// <summary>The last priority queued to the host (LLViewerMediaImpl::setPriority sends on change only).</summary>
        internal EPriority LastPriority = (EPriority)(-1);

        public MediaPluginRequest Request { get; }

        public MediaPluginProxy(MediaPluginRequest request, IMediaPluginOwner owner)
        {
            Request = request;
            mOwner = owner;
            mChannel = new MediaPluginChannel();
            request.Channel = mChannel;
            mSetWidth = request.Width;
            mSetHeight = request.Height;
            mZoomFactor = request.ZoomFactor;
        }

        /// <summary>Hand the request to the host (newSourceFromMediaType's media_source->init()).</summary>
        internal void Launch() => MediaPlugins.Host.Create(Request);

        /// <summary>LLPluginClassMedia's destructor (setDeleteOK + the shared pointer letting go).</summary>
        internal void Destroy()
        {
            if (mDeleted) return;
            mDeleted = true;
            mOwner = null;
            mChannel.Destroyed = true;
            MediaPlugins.Host.Destroy(Request);
        }

        private MediaPluginState S => mChannel.State;

        private void Q(MediaPluginCommand c)
        {
            if (!mDeleted) mChannel.Commands.Enqueue(c);
        }

        private void Q(MediaPluginOp op) => Q(new MediaPluginCommand { Op = op });

        // ---- commands ----
        public void loadURI(string uri) => Q(new MediaPluginCommand { Op = MediaPluginOp.LoadURI, S = uri });

        public void setSize(int width, int height)
        {
            // LLPluginClassMedia::setSize: a non-positive size means "use the default"
            mSetWidth = width > 0 ? width : -1;
            mSetHeight = height > 0 ? height : -1;
            Q(new MediaPluginCommand { Op = MediaPluginOp.SetSize, I0 = width, I1 = height });
        }

        public void setAutoScale(bool auto_scale) => Q(new MediaPluginCommand { Op = MediaPluginOp.SetAutoScale, B = auto_scale });
        public void setLoop(bool loop) => Q(new MediaPluginCommand { Op = MediaPluginOp.SetLoop, B = loop });

        public void mouseEvent(EMouseEventType type, int button, int x, int y, uint modifiers) =>
            Q(new MediaPluginCommand { Op = MediaPluginOp.MouseEvent, I0 = (int)type, I1 = button, I2 = x, I3 = y, U = modifiers });

        public void scrollEvent(int x, int y, int clicks_x, int clicks_y, uint modifiers) =>
            Q(new MediaPluginCommand { Op = MediaPluginOp.ScrollEvent, I0 = x, I1 = y, I2 = clicks_x, I3 = clicks_y, U = modifiers });

        public bool keyEvent(EKeyEventType type, int key_code, uint modifiers, Teleport.JsonValue native_key_data)
        {
            // LLPluginClassMedia::keyEvent returns false only for keys it filters out (none here: the host filters).
            Q(new MediaPluginCommand { Op = MediaPluginOp.KeyEvent, I0 = (int)type, I1 = key_code, U = modifiers, Json = native_key_data });
            return true;
        }

        public void textInput(string text, uint modifiers, Teleport.JsonValue native_key_data) =>
            Q(new MediaPluginCommand { Op = MediaPluginOp.TextInput, S = text, U = modifiers, Json = native_key_data });

        public void focus(bool focused) => Q(new MediaPluginCommand { Op = MediaPluginOp.Focus, B = focused });
        public void start(float rate = 1.0f) => Q(new MediaPluginCommand { Op = MediaPluginOp.Start, D = rate });
        public void stop() => Q(MediaPluginOp.Stop);
        public void pause() => Q(MediaPluginOp.Pause);
        public void seek(float time) => Q(new MediaPluginCommand { Op = MediaPluginOp.Seek, D = time });
        // LLPluginClassMedia::setVolume: sent only when it moved past the epsilon (LLViewerMediaImpl::update calls
        // updateVolume every frame)
        private float mRequestedVolume = -1.0f;
        public void setVolume(float volume)
        {
            // VLC's volume is integer, 0 to 100 range. When converted from float,
            // changes below 0.01 won't be noticed by VLC.
            // CEF's audio range is DWORD, 0 to 65535. But changes so small are
            // inaudible and don't warrant the overhead, so use a bigger epsilon
            // to avoid extra messages and locking.
            const float VOLUME_EPSILON = 0.002f;
            if (System.Math.Abs(volume - mRequestedVolume) > VOLUME_EPSILON)
            {
                mRequestedVolume = volume;
                Q(new MediaPluginCommand { Op = MediaPluginOp.SetVolume, D = volume });
            }
        }
        public void browse_back() => Q(MediaPluginOp.BrowseBack);
        public void browse_forward() => Q(MediaPluginOp.BrowseForward);
        public void browse_stop() => Q(MediaPluginOp.BrowseStop);
        public void browse_reload(bool ignore_cache = false) => Q(new MediaPluginCommand { Op = MediaPluginOp.BrowseReload, B = ignore_cache });
        public void executeJavaScript(string code) => Q(new MediaPluginCommand { Op = MediaPluginOp.ExecuteJavaScript, S = code });

        public void set_page_zoom_factor(double factor)
        {
            mZoomFactor = factor;
            Q(new MediaPluginCommand { Op = MediaPluginOp.SetPageZoomFactor, D = factor });
        }

        public void setBackgroundColor(LLColor4 color) => Q(new MediaPluginCommand { Op = MediaPluginOp.SetBackgroundColor, Color = color });
        public void setPriority(EPriority priority) => Q(new MediaPluginCommand { Op = MediaPluginOp.SetPriority, I0 = (int)priority });
        public void setLowPrioritySizeLimit(int size) => Q(new MediaPluginCommand { Op = MediaPluginOp.SetLowPrioritySizeLimit, I0 = size });
        public void clear_cache() => Q(MediaPluginOp.ClearCache);
        public void clear_cookies() => Q(MediaPluginOp.ClearCookies);
        public void cookies_enabled(bool enable) => Q(new MediaPluginCommand { Op = MediaPluginOp.CookiesEnabled, B = enable });
        public void proxy_setup(bool enable, string host, int port) => Q(new MediaPluginCommand { Op = MediaPluginOp.ProxySetup, B = enable, S = host, I0 = port });
        public void setBrowserUserAgent(string user_agent) => Q(new MediaPluginCommand { Op = MediaPluginOp.SetBrowserUserAgent, S = user_agent });
        public void proxyWindowOpened(string target, string uuid) => Q(new MediaPluginCommand { Op = MediaPluginOp.ProxyWindowOpened, S = target, S2 = uuid });
        public void proxyWindowClosed(string uuid) => Q(new MediaPluginCommand { Op = MediaPluginOp.ProxyWindowClosed, S = uuid });
        public void sendAuthResponse(bool ok, string username, string password) => Q(new MediaPluginCommand { Op = MediaPluginOp.SendAuthResponse, B = ok, S = username, S2 = password });

        public void sendPickFileResponse(IReadOnlyList<string> files)
        {
            Teleport.JsonValue arr = Teleport.JsonValue.Array();
            if (files != null) foreach (string f in files) arr.Add(Teleport.JsonValue.String(f));
            Q(new MediaPluginCommand { Op = MediaPluginOp.SendPickFileResponse, Json = arr });
        }

        public void undo() => Q(MediaPluginOp.Undo);
        public void redo() => Q(MediaPluginOp.Redo);
        public void cut() => Q(MediaPluginOp.Cut);
        public void copy() => Q(MediaPluginOp.Copy);
        public void paste() => Q(MediaPluginOp.Paste);
        public void doDelete() => Q(MediaPluginOp.DoDelete);
        public void selectAll() => Q(MediaPluginOp.SelectAll);
        public void jsEnableObject(bool enable) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsEnableObject, B = enable });
        public void jsAgentLocationEvent(double x, double y, double z) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsAgentLocationEvent, D = x, D2 = y, D3 = z });
        public void jsAgentGlobalLocationEvent(double x, double y, double z) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsAgentGlobalLocationEvent, D = x, D2 = y, D3 = z });
        public void jsAgentOrientationEvent(double angle) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsAgentOrientationEvent, D = angle });
        public void jsAgentRegionEvent(string region_name) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsAgentRegionEvent, S = region_name });
        public void jsAgentLanguageEvent(string language) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsAgentLanguageEvent, S = language });
        public void jsAgentMaturityEvent(string maturity) => Q(new MediaPluginCommand { Op = MediaPluginOp.JsAgentMaturityEvent, S = maturity });
        public void ignore_ssl_cert_errors(bool ignore) => Q(new MediaPluginCommand { Op = MediaPluginOp.IgnoreSslCertErrors, B = ignore });
        public void addCertificateFilePath(string path) => Q(new MediaPluginCommand { Op = MediaPluginOp.AddCertificateFilePath, S = path });
        public void injectOpenIDCookie() => Q(MediaPluginOp.InjectOpenIDCookie);

        public void idle()
        {
            // Dispatch what the host sent since the last idle, in order (LLPluginClassMedia::receivePluginMessage ->
            // mediaEvent -> mOwner->handleMediaEvent). The owner may destroy us mid-way: stop then.
            int budget = 256;
            while (!mDeleted && budget-- > 0 && mChannel.Events.TryDequeue(out MediaPluginEvent ev))
            {
                if (ev.State != null) mChannel.State = ev.State;
                mCurrentEvent = ev;
                mOwner?.handleMediaEvent(this, ev.Event);
            }
        }

        // ---- state ----
        public bool isPluginExited() => S.PluginExited;
        public bool textureValid() => S.TextureValid;
        public EMediaStatus getStatus() => S.Status;
        public double getCurrentTime() => S.CurrentTime;
        public double getDuration() => S.Duration;
        public bool pluginSupportsMediaTime() => S.SupportsMediaTime;
        public bool pluginSupportsMediaBrowser() => S.SupportsMediaBrowser;
        public int getTextureWidth() => S.TextureWidth;
        public int getTextureHeight() => S.TextureHeight;
        public int getTextureDepth() => S.TextureDepth;
        public int getWidth() => S.Width;
        public int getHeight() => S.Height;
        public int getFullWidth() => S.FullWidth;
        public int getFullHeight() => S.FullHeight;
        public int getSetWidth() => mSetWidth;
        public int getSetHeight() => mSetHeight;
        public double getZoomFactor() => mZoomFactor;
        public bool getHistoryBackAvailable() => S.HistoryBackAvailable;
        public bool getHistoryForwardAvailable() => S.HistoryForwardAvailable;
        public string getLocation() => mCurrentEvent.Location ?? S.Location ?? "";
        public string getNavigateURI() => mCurrentEvent.NavigateURI ?? S.NavigateURI ?? "";
        public string getMediaName() => S.MediaName ?? "";
        public string getStatusText() => S.StatusText ?? "";
        public int getProgressPercent() => S.Progress;
        public double getCPUUsage() => S.CPUUsage;
        public bool canUndo() => S.CanUndo;
        public bool canRedo() => S.CanRedo;
        public bool canCut() => S.CanCut;
        public bool canCopy() => S.CanCopy;
        public bool canPaste() => S.CanPaste;
        public bool canDoDelete() => S.CanDoDelete;
        public bool canSelectAll() => S.CanSelectAll;

        public string getClickURL() => mCurrentEvent.ClickURL ?? "";
        public string getClickTarget() => mCurrentEvent.ClickTarget ?? "";
        public string getClickNavType() => mCurrentEvent.ClickNavType ?? "";
        public string getClickUUID() => mCurrentEvent.ClickUUID ?? "";
        public string getCursorName() => mCurrentEvent.CursorName ?? "";
        public string getAuthURL() => mCurrentEvent.AuthURL ?? "";
        public string getAuthRealm() => mCurrentEvent.AuthRealm ?? "";
        public string getFileDownloadFilename() => mCurrentEvent.FileDownloadFilename ?? "";
        public bool getIsMultipleFilePick() => mCurrentEvent.IsMultipleFilePick;
        public int getGeometryX() => mCurrentEvent.GeometryX;
        public int getGeometryY() => mCurrentEvent.GeometryY;
        public int getGeometryWidth() => mCurrentEvent.GeometryWidth;
        public int getGeometryHeight() => mCurrentEvent.GeometryHeight;
        public string getHoverText() => mCurrentEvent.HoverText ?? "";
        public string getHoverLink() => mCurrentEvent.HoverLink ?? "";
    }
}
