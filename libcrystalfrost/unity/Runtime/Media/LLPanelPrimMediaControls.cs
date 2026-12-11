// libcrystalfrost - newview/llpanelprimmediacontrols.cpp: the media controls bar over the focused / hovered media face.
// Firestorm's panel logic runs here on the media thread (updateShape's widget states, the inactivity / fade timers,
// draw()'s fade and clearFaceOnFade, every MediaCtrl.* handler); the renderer draws panel_prim_media_controls.xml in
// Frost Glass from the published State, in the Frost Glass binder's format ("widgets" by XUI name), and sends the
// user's input back through PostInput. The bar's placement (updateShape's "Calculate position and shape of the
// controls") is ComputeShape: the native side sends the face's 8 extent corners (LLViewerMediaFocus::
// updateControlsShape, input event "controls_shape") and the renderer projects them every frame with its own camera,
// so the bar never lags the camera.
// Media worker thread, except ComputeShape / ControlsBackgroundArea / Alpha (pure, any thread) and PostInput /
// SetPointerState (any thread, never block).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Diagnostics;
using CrystalFrost.Runtime.Teleport;
using CrystalFrost.Runtime.UI.Layout;

namespace CrystalFrost.Runtime.Media
{
    public static class LLPanelPrimMediaControls
    {
        // ---- panel_prim_media_controls.xml's <string>s (postBuild reads them with getString) ----
        public const float kSkipStep = 0.2f;            // skip_step
        public const int kMinWidth = 300;               // min_width
        public const int kMinHeight = 75;               // min_height
        public const int kTopWorldViewAvoidZone = 50;   // top_world_view_avoid_zone
        // zoom_*_padding: the zoom itself is native (port/llviewermediafocus.cpp, kZoom*Padding)

        const float EXCEEDING_ZOOM_DISTANCE = 0.5f;
        const int ADDR_LEFT_PAD = 3;

        // LLPanelPrimMediaControls::EZoomLevel (port/seams/llviewermediafocus.h)
        const int ZOOM_NONE = 0;

        /// <summary>What the renderer draws (immutable; swapped whole). Main thread reads <see cref="Current"/>.</summary>
        public sealed class State
        {
            /// <summary>LLView::getVisible of the panel.</summary>
            public bool Visible;
            /// <summary>Bumped when <see cref="Widgets"/> changes.</summary>
            public int Version;
            /// <summary>{"widgets": {xui name: {visible, enabled, toggled, value, text, rev}}} (the binder's "state").</summary>
            public string Widgets = "{\"widgets\":{}}";
            /// <summary>The face's 8 extent corners (24 floats), the agent frame, or the HUD frame when IsHud; null: none.</summary>
            public float[] Corners;
            public bool IsHud;
            /// <summary>draw(): the control background image is drawn (no media data, or MEDIA_PERM_CONTROL).</summary>
            public bool DrawBackground;
            /// <summary>mFadeTimer: started at this Stopwatch timestamp (0: not fading).</summary>
            public long FadeStart;
            /// <summary>MediaControlFadeTime.</summary>
            public float FadeTime = 1.5f;
            /// <summary>Bumped when Firestorm gives keyboard focus back to the media (onCommitURL:
            /// gFocusMgr.setKeyboardFocus(LLViewerMediaFocus)): the renderer drops its text field's focus.</summary>
            public int ReleaseFocus;
            /// <summary>The target (for the renderer's own bookkeeping).</summary>
            public LLUUID ObjectId;
            public int Face;
        }

        private static volatile State sCurrent = new State();

        /// <summary>The newest published state (any thread, never blocks).</summary>
        public static State Current => sCurrent;

        /// <summary>
        /// draw(): the alpha the panel is drawn with now (mFadeTimer's lerp from 1 to 0 over MediaControlFadeTime).
        /// Any thread; the renderer calls it every frame so the fade is smooth.
        /// </summary>
        public static float Alpha(State s)
        {
            if (s == null || s.FadeStart == 0) return 1f;
            float time = (float)((Stopwatch.GetTimestamp() - s.FadeStart) / (double)Stopwatch.Frequency);
            float fade = s.FadeTime > 0f ? time / s.FadeTime : 1f;
            return Math.Max(LLMath.Lerp(1f, 0f, fade), 0f);
        }

        // ---- the renderer's pointer state (any thread writes; the media thread reads) ----
        private static volatile bool sMouseOver;        // isMouseOver(): a visible control under the cursor
        private static volatile bool sHasFocus;         // hasFocus(): the URL editor has keyboard focus
        private static volatile int sCursorX, sCursorY; // getWindow()->getCursorPosition

        /// <summary>
        /// The renderer, every frame: whether a visible control is under the cursor (isMouseOver's hit test of the
        /// controls stack), whether the panel has keyboard focus (its URL editor), and the cursor position (any
        /// units: only its changes count). Never blocks.
        /// </summary>
        public static void SetPointerState(bool mouseOver, bool hasFocus, int cursorX, int cursorY)
        {
            sMouseOver = mouseOver;
            sHasFocus = hasFocus;
            sCursorX = cursorX;
            sCursorY = cursorY;
        }

        /// <summary>
        /// The user's input from the renderer's window, in the binder's form (action, fields): "button" {name},
        /// "commit" {name, value|text}, "edit" {name, text}, and the panel's own: "slider_down" / "slider_up"
        /// {name, value} (slider_bar mouse_down/up_callback), "volume_hover" {hover} (mouseenter / mouseleave
        /// callbacks), "url_focus" (the URL editor's focus received), "pointer" (handleMouseDown / Up /
        /// ScrollWheel / KeyHere: the inactivity timer restarts). Any thread; runs on the media thread in order.
        /// </summary>
        public static void PostInput(string action, JsonValue fields)
        {
            MediaService.Post(() => OnInput(action, fields ?? JsonValue.Object()));
        }

        // ---- media thread state (LLPanelPrimMediaControls' members) ----
        private sealed class FrameTimer
        {
            // LLFrameTimer as the panel uses it: start() = reset and run, stop(), getStarted(), getElapsedTimeF32()
            private long mStart;
            private bool mStarted;
            public void start() { mStart = Stopwatch.GetTimestamp(); mStarted = true; }
            public void reset() { mStart = Stopwatch.GetTimestamp(); }
            public void stop() { mStarted = false; }
            public bool getStarted() => mStarted;
            public long StartStamp => mStart;
            public float getElapsedTimeF32() =>
                (float)((Stopwatch.GetTimestamp() - mStart) / (double)Stopwatch.Frequency);
        }

        private static bool sSubscribed;
        private static bool mVisible;
        private static string mCurrentURL = "";
        private static string mPreviousURL = "";
        private static bool mPauseFadeout;
        private static bool mUpdateSlider = true;
        private static bool mClearFaceOnFade;
        private static double mMovieDuration;
        private static LLUUID mTargetObjectID;
        private static int mTargetObjectFace;
        private static LLUUID mTargetImplID;
        private static LLVector3 mTargetObjectNormal;
        private static int mVolumeSliderVisible;
        private static bool mHideImmediately;
        private static bool mSecureURL;
        private static double mMediaPlaySliderCtrlMouseDownValue;
        private static readonly FrameTimer mInactivityTimer = new FrameTimer();
        private static readonly FrameTimer mFadeTimer = new FrameTimer();
        private static int mLastCursorX = int.MinValue, mLastCursorY = int.MinValue;
        private static int mReleaseFocus;

        // the widgets' values the panel keeps (the llui controls' own state in Firestorm)
        private static float mVolumeSliderValue = 0.5f;     // volume_slider initial_value
        private static float mPlaySliderValue;
        private static bool mPlaySliderEnabled = true;
        private static bool mMuteToggle;
        private static string mAddressText = "";
        private static int mAddressRev;
        private static float mProgressValue;

        // the native zoom state and face geometry ("controls_shape")
        private static int mCurrentZoom = ZOOM_NONE;
        private static LLUUID mZoomObjectID;
        private static int mZoomObjectFace;
        private static LLVector3d mZoomedCameraPos;
        private static float[] mCorners;
        private static bool mShapeIsHud;
        private static LLUUID mShapeObjectID;
        private static int mShapeFace;

        // widget states, by XUI name, built each update
        private static JsonValue sWidgets = JsonValue.Object();
        private static string sLastWidgets = "";
        private static int sVersion;
        private static bool sWatched;

        private static JsonValue W(string name)
        {
            JsonValue w = sWidgets[name];
            if (w == null || !w.IsObject)
            {
                w = JsonValue.Object();
                sWidgets.Set(name, w);
            }
            return w;
        }

        private static void setVisible(string name, bool v) => W(name).Set("visible", v);
        private static void setEnabled(string name, bool v) => W(name).Set("enabled", v);

        // A layout panel's enabled state reaches its control (llui: isInEnabledChain)
        private static void setPanelEnabled(string panel, string control, bool v)
        {
            setEnabled(panel, v);
            if (control != null) setEnabled(control, v);
        }

        // ---- the bridge -------------------------------------------------------------------------------------------

        private static void EnsureSubscribed()
        {
            if (sSubscribed) return;
            sSubscribed = true;
            MediaFocusInput.ControlsFaceChanged += (obj, face, media, focused) => setMediaFace(obj, face, media);
        }

        /// <summary>Input event "controls_shape" (LLViewerMediaFocus::updateControlsShape). Media thread.</summary>
        internal static void OnShapeEvent(JsonValue e)
        {
            EnsureSubscribed();
            mShapeObjectID = e["object"].AsUUID();
            mShapeFace = e["face"].AsInt();
            mShapeIsHud = e["is_hud"].AsBool();
            mCurrentZoom = e["zoom"].AsInt();
            mZoomObjectID = e["zoom_object"].AsUUID();
            mZoomObjectFace = e["zoom_face"].AsInt();
            mZoomedCameraPos = e["zoomed_camera_pos_global"].AsVec3d();
            JsonValue n = e["normal"];
            if (n != null && n.IsArray && n.Count >= 3)
            {
                mTargetObjectNormal = new LLVector3((float)n[0].AsDouble(), (float)n[1].AsDouble(), (float)n[2].AsDouble());
            }
            JsonValue c = e["corners"];
            if (c != null && c.IsArray && c.Count == 24)
            {
                var corners = new float[24];
                for (int i = 0; i < 24; i++) corners[i] = (float)c[i].AsDouble();
                mCorners = corners;
            }
            else
            {
                mCorners = null;
            }
        }

        /// <summary>Once per media tick (MediaFocusInput.PublishFaceTable): updateShape, then draw()'s logic.</summary>
        internal static void Tick()
        {
            EnsureSubscribed();
            if (!sWatched)
            {
                sWatched = true;
                // the controls' settings in the bridge snapshot (the native side merges the names)
                JsonValue names = JsonValue.Array();
                names.Add(JsonValue.String("MediaControlTimeout"));
                names.Add(JsonValue.String("MediaControlFadeTime"));
                names.Add(JsonValue.String("PrimMediaControlsUseHoverControlSet"));
                MediaNative.Op(JsonValue.Object().Set("op", "watch_settings").Set("names", names));
                mInactivityTimer.reset();
                mInactivityTimer.start();
                mFadeTimer.stop();
            }

            // LLViewerMediaFocus::update calls setMediaFace every frame, and setMediaFace calls updateShape
            updateShape();
            if (mVisible)
            {
                draw();
            }
            Publish();
        }

        // gSavedSettings, with app_settings/settings.xml's defaults until the snapshot has the names
        private static float SettingF32(string name, float def)
        {
            JsonValue s = MediaService.Snapshot?.Root["settings"];
            return s != null && s.Has(name) && !s[name].IsNull ? (float)s[name].AsDouble() : def;
        }

        private static bool SettingBOOL(string name, bool def)
        {
            JsonValue s = MediaService.Snapshot?.Root["settings"];
            return s != null && s.Has(name) && !s[name].IsNull ? s[name].AsBool() : def;
        }

        private static float mInactiveTimeout => SettingF32("MediaControlTimeout", 3.0f);
        private static float mControlFadeTime => SettingF32("MediaControlFadeTime", 1.5f);

        // ---- LLPanelPrimMediaControls ----------------------------------------------------------------------------

        // libcrystalfrost: media_impl is the impl's media texture id; the pick normal arrives with "controls_shape"
        private static void setMediaFace(LLUUID objectId, int face, LLUUID mediaId)
        {
            LLViewerMediaImpl media_impl = mediaId.notNull() ? LLViewerMedia.getMediaImplFromTextureID(mediaId) : null;
            if (media_impl != null && objectId.notNull())
            {
                LLUUID prev_id = mTargetImplID;
                mTargetImplID = media_impl.getMediaTextureID();
                mTargetObjectID = objectId;
                mTargetObjectFace = face;
                mClearFaceOnFade = false;

                if (prev_id != mTargetImplID)
                    mVolumeSliderValue = media_impl.getVolume();
            }
            else
            {
                // This happens on a timer now.
                mClearFaceOnFade = true;
            }

            updateShape();
        }

        private static void focusOnTarget()
        {
            // Sets the media focus to the current target of the LLPanelPrimMediaControls.
            // This is how we transition from hover to focus when the user clicks on a control.
            LLViewerMediaImpl media_impl = getTargetMediaImpl();
            if (media_impl != null)
            {
                if (!media_impl.hasFocus())
                {
                    // The current target doesn't have media focus -- focus on it.
                    // libcrystalfrost: LLViewerMediaFocus is native (op set_focus_face)
                    JsonValue n = JsonValue.Array();
                    n.Add(JsonValue.Number(mTargetObjectNormal.X));
                    n.Add(JsonValue.Number(mTargetObjectNormal.Y));
                    n.Add(JsonValue.Number(mTargetObjectNormal.Z));
                    MediaNative.Op(JsonValue.Object().Set("op", "set_focus_face").Set("media_id", mTargetImplID)
                        .Set("object", mTargetObjectID).Set("face", mTargetObjectFace).Set("normal", n));
                }
            }
        }

        private static LLViewerMediaImpl getTargetMediaImpl() =>
            mTargetImplID.notNull() ? LLViewerMedia.getMediaImplFromTextureID(mTargetImplID) : null;

        // gObjectList.findObject: the object's media half (every LLVOVolume with media has one)
        private static MediaObject getTargetObject()
        {
            MediaObject o = mTargetObjectID.notNull() ? MediaObjects.Find(mTargetObjectID) : null;
            return o != null && !o.isDead() ? o : null;
        }

        private static IMediaPlugin getTargetMediaPlugin()
        {
            LLViewerMediaImpl impl = getTargetMediaImpl();
            return impl != null && impl.hasMedia() ? impl.getMediaPlugin() : null;
        }

        private static void setPanelVisible(bool v) => mVisible = v;

        private static void updateShape()
        {
            LLViewerMediaImpl media_impl = getTargetMediaImpl();
            MediaObject objectp = getTargetObject();

            bool floater_tools_visible = MediaService.Snapshot != null && MediaService.Snapshot.Root["floater_tools_visible"].AsBool();
            if (media_impl == null || floater_tools_visible)
            {
                setPanelVisible(false);
                return;
            }

            IMediaPlugin media_plugin = null;
            if (media_impl.hasMedia())
            {
                media_plugin = media_impl.getMediaPlugin();
            }

            // LLViewerParcelMgr::getAgentParcel()->getMediaAllowNavigate()
            JsonValue parcel = MediaService.Snapshot?.Root["agent_parcel"];
            // CF-DEVIATION: Firestorm always has an agent parcel here; without one (before the parcel arrives) navigation
            // is allowed, as the parcel's default (LLParcel::init: mMediaAllowNavigate = true)
            bool can_navigate = parcel == null || !parcel.IsObject || !parcel.Has("media_allow_navigate") ||
                                parcel["media_allow_navigate"].AsBool();
            bool enabled = false;
            bool is_zoomed = (mCurrentZoom != ZOOM_NONE) && (mTargetObjectID == mZoomObjectID) &&
                             (mTargetObjectFace == mZoomObjectFace) && !isZoomDistExceeding();

            // There is no such thing as "has_focus" being different from normal controls set
            // anymore (as of user feedback from bri 10/09).  So we cheat here and force 'has_focus'
            // to 'true' (or, actually, we use a setting)
            bool has_focus = SettingBOOL("PrimMediaControlsUseHoverControlSet", false) ? media_impl.hasFocus() : true;
            setPanelVisible(enabled);

            if (objectp != null)
            {
                bool hasPermsControl = true;
                bool mini_controls = false;
                LLMediaEntry media_data = objectp.getTEMediaData(mTargetObjectFace);
                if (media_data != null)
                {
                    // Don't show the media controls if we do not have permissions
                    enabled = objectp.hasMediaPermission(media_data, MediaObject.MediaPermType.MEDIA_PERM_CONTROL);
                    hasPermsControl = objectp.hasMediaPermission(media_data, MediaObject.MediaPermType.MEDIA_PERM_CONTROL);
                    mini_controls = (LLMediaEntry.MediaControls.MINI == media_data.Controls);
                }
                bool is_hud = objectp.isHUDAttachment();

                //
                // Set the state of the buttons
                //

                // XXX RSP: TODO: FIXME: clean this up so that it is clearer what mode we are in,
                // and that only the proper controls get made visible/enabled according to that mode.
                setVisible("back", has_focus);
                setVisible("fwd", has_focus);
                setVisible("reload", has_focus);
                setVisible("stop", false);
                setVisible("home", has_focus);
                setVisible("zoom_frame", !is_zoomed);
                setVisible("close", is_zoomed);
                setVisible("new_window", true);
                setVisible("media_address", has_focus && !mini_controls);
                setVisible("media_play_position", has_focus && !mini_controls);
                setVisible("media_volume", false);

                setVisible("media_whitelist_flag", !mini_controls && (media_data != null) ? media_data.WhiteListEnable : false);
                // Disable zoom if HUD
                setPanelEnabled("zoom_frame", "zoom_frame_btn", !is_hud);
                setPanelEnabled("close", "close_btn", !is_hud);
                mSecureURL = false;
                mCurrentURL = media_impl.getCurrentMediaURL() ?? "";

                setPanelEnabled("back", "back_btn", media_impl.canNavigateBack() && can_navigate);
                setPanelEnabled("fwd", "fwd_btn", media_impl.canNavigateForward() && can_navigate);
                setPanelEnabled("stop", "stop_btn", has_focus && can_navigate);
                setPanelEnabled("home", "home_btn", has_focus && can_navigate);
                EMediaStatus result = media_impl.hasMedia() ? media_plugin.getStatus() : EMediaStatus.MEDIA_NONE;

                setVisible("media_volume", has_focus);
                setPanelEnabled("media_volume", "media_mute_button", has_focus);
                setEnabled("volume_slider", has_focus && shouldVolumeSliderBeVisible());
                setVisible("volume_slider", has_focus && shouldVolumeSliderBeVisible());

                if (media_plugin != null && media_plugin.pluginSupportsMediaTime())
                {
                    setPanelEnabled("reload", "reload_btn", false);
                    setVisible("reload", false);
                    setVisible("media_stop", has_focus);
                    setVisible("home", has_focus);
                    setVisible("back", false);
                    setVisible("fwd", false);
                    setVisible("media_address", false);
                    setPanelEnabled("media_address", "media_address_url", false);
                    setVisible("media_play_position", has_focus && !mini_controls);
                    setEnabled("media_play_position", has_focus && !mini_controls);
                    setVisible("skip_forward", has_focus && !mini_controls);
                    setPanelEnabled("skip_forward", "skip_forward_btn", has_focus && !mini_controls);
                    setVisible("skip_back", has_focus && !mini_controls);
                    setPanelEnabled("skip_back", "skip_back_btn", has_focus && !mini_controls);

                    setVisible("media_volume", has_focus);
                    setPanelEnabled("media_volume", "media_mute_button", has_focus);
                    setEnabled("volume_slider", has_focus && shouldVolumeSliderBeVisible());
                    setVisible("volume_slider", has_focus && shouldVolumeSliderBeVisible());

                    setVisible("media_whitelist_flag", false);
                    mSecureURL = false;
                    // CF-CUT(MEDIA): mMediaPanelScroll and the scroll buttons are not in panel_prim_media_controls.xml
                    // (postBuild's findChild finds none), so the scroll handling never runs

                    float volume = media_impl.getVolume();
                    // movie's url changed
                    if (mCurrentURL != mPreviousURL)
                    {
                        mMovieDuration = media_plugin.getDuration();
                        mPreviousURL = mCurrentURL;
                    }

                    if (mMovieDuration == 0)
                    {
                        mMovieDuration = media_plugin.getDuration();
                        mPlaySliderValue = 0f;
                        mPlaySliderEnabled = false;
                    }
                    // TODO: What if it's not fully loaded

                    if (mUpdateSlider && mMovieDuration != 0)
                    {
                        double current_time = media_plugin.getCurrentTime();
                        float percent = (float)(current_time / mMovieDuration);
                        mPlaySliderValue = percent;
                        mPlaySliderEnabled = true;
                    }

                    // video volume
                    if (volume <= 0.0)
                    {
                        mMuteToggle = true;
                    }
                    else if (volume >= 1.0)
                    {
                        mMuteToggle = false;
                    }
                    else
                    {
                        mMuteToggle = false;
                    }

                    switch (result)
                    {
                        case EMediaStatus.MEDIA_PLAYING:
                            setPanelEnabled("play", "play_btn", false);
                            setVisible("play", false);
                            setPanelEnabled("pause", "pause_btn", true);
                            setVisible("pause", has_focus);
                            break;
                        case EMediaStatus.MEDIA_PAUSED:
                        default:
                            setPanelEnabled("pause", "pause_btn", false);
                            setVisible("pause", false);
                            setPanelEnabled("play", "play_btn", true);
                            setVisible("play", has_focus);
                            break;
                    }
                }
                else   // web based
                {
                    if (media_plugin != null)
                    {
                        mCurrentURL = media_plugin.getLocation() ?? "";
                    }
                    else
                    {
                        mCurrentURL = "";
                    }

                    setVisible("play", false);
                    setVisible("pause", false);
                    setVisible("media_stop", false);
                    setVisible("media_address", has_focus && !mini_controls);
                    setPanelEnabled("media_address", "media_address_url", has_focus && !mini_controls);
                    setVisible("media_play_position", false);
                    setEnabled("media_play_position", false);
                    setVisible("skip_forward", false);
                    setPanelEnabled("skip_forward", "skip_forward_btn", false);
                    setVisible("skip_back", false);
                    setPanelEnabled("skip_back", "skip_back_btn", false);

                    if (media_impl.getVolume() <= 0.0)
                    {
                        mMuteToggle = true;
                    }
                    else
                    {
                        mMuteToggle = false;
                    }

                    // CF-CUT(MEDIA): mMediaPanelScroll (not in the XUI, see above)
                    // TODO: get the secure lock bool from media plug in
                    string prefix = "https://";
                    string test_prefix = mCurrentURL.Length >= prefix.Length ? mCurrentURL.Substring(0, prefix.Length) : mCurrentURL;
                    test_prefix = test_prefix.ToLowerInvariant();
                    mSecureURL = has_focus && (test_prefix == prefix);

                    // CF-DEVIATION: mMediaAddress->setTextPadding(left_pad, 0) is published as "text_pad_left" (the
                    // lock icon's width, 16, or ADDR_LEFT_PAD); the Frost Glass line editor keeps its own padding
                    W("media_address_url").Set("text_pad_left", mSecureURL ? 16 : ADDR_LEFT_PAD);

                    if (mCurrentURL != mPreviousURL)
                    {
                        setCurrentURL();
                        mPreviousURL = mCurrentURL;
                    }

                    if (result == EMediaStatus.MEDIA_LOADING)
                    {
                        setPanelEnabled("reload", "reload_btn", false);
                        setVisible("reload", false);
                        setPanelEnabled("stop", "stop_btn", true);
                        setVisible("stop", has_focus);
                    }
                    else
                    {
                        setPanelEnabled("reload", "reload_btn", true);
                        setVisible("reload", has_focus);
                        setPanelEnabled("stop", "stop_btn", false);
                        setVisible("stop", false);
                    }
                }

                if (media_plugin != null)
                {
                    //
                    // Handle progress bar
                    //
                    if (EMediaStatus.MEDIA_LOADING == media_plugin.getStatus())
                    {
                        setVisible("media_progress_indicator", true);
                        mProgressValue = media_plugin.getProgressPercent();
                    }
                    else
                    {
                        setVisible("media_progress_indicator", false);
                    }
                }

                // CF-CUT(MEDIA): "Handle Scrolling" (mScrollState stays SCROLL_NONE: no scroll buttons in the XUI)

                // Web plugins and HUD may have media controls invisible for user, but still need scroll mouse events.
                // LLView checks for visibleEnabledAndContains() and won't pass events to invisible panel, so instead
                // of hiding whole panel hide each control instead (if user has no perms).
                if (!is_hud && (media_plugin == null || media_plugin.pluginSupportsMediaTime()))
                {
                    setPanelVisible(enabled);
                }
                else
                {
                    if (!hasPermsControl)
                    {
                        setVisible("back", false);
                        setVisible("fwd", false);
                        setVisible("reload", false);
                        setVisible("stop", false);
                        setVisible("home", false);
                        setVisible("zoom_frame", false);
                        setVisible("close", false);
                        setVisible("new_window", false);
                        setVisible("media_address", false);
                        setVisible("media_play_position", false);
                        setVisible("media_volume", false);
                        setVisible("media_progress_indicator", false);
                        setVisible("volume_slider", false);
                    }

                    setPanelVisible(true);
                }

                //
                // Calculate position and shape of the controls
                //
                // libcrystalfrost: the corners come from the native side ("controls_shape") and the renderer projects
                // them every frame (ComputeShape); here they are only matched to the target
                // (published in Publish)

                // Test mouse position to see if the cursor is stationary
                int cx = sCursorX, cy = sCursorY;

                // If last pos is not equal to current pos, the mouse has moved
                // We need to reset the timer, and make sure the panel is visible
                if (cx != mLastCursorX || cy != mLastCursorY)
                {
                    mInactivityTimer.start();
                    mLastCursorX = cx;
                    mLastCursorY = cy;
                }

                if (isMouseOver() || hasFocus())
                {
                    // Never fade the controls if the mouse is over them or they have keyboard focus.
                    mFadeTimer.stop();
                }
                else if (!mClearFaceOnFade && (mInactivityTimer.getElapsedTimeF32() < mInactiveTimeout))
                {
                    // Mouse is over the object, but has not been stationary for long enough to fade the UI
                    mFadeTimer.stop();
                }
                else if (!mFadeTimer.getStarted())
                {
                    // we need to start fading the UI (and we have not already started)
                    mFadeTimer.reset();
                    mFadeTimer.start();
                }
            }
        }

        // draw(): the fade, clearFaceOnFade, the lock icon and the background (the drawing itself is the renderer's)
        private static void draw()
        {
            // CF-PORT-NEXT(MEDIA): impl->getCurrentNotification() -> showNotification / hideNotification (the
            // LLWindowShade over media_region)

            if (mHideImmediately)
            {
                //hide this panel
                clearFaceOnFade();

                mHideImmediately = false;
            }
            else if (mFadeTimer.getStarted())
            {
                float time = mFadeTimer.getElapsedTimeF32();
                // alpha *= llmax(lerp(1.f, 0.f, time / mControlFadeTime), 0.0f): the renderer computes it (Alpha)

                if (time >= mControlFadeTime)
                {
                    //hide this panel
                    clearFaceOnFade();
                }
            }

            // Show/hide the lock icon for secure browsing
            setVisible("media_secure_lock_flag", mSecureURL && !hasFocus());
        }

        private static bool isMouseOver() => mVisible && sMouseOver;

        // LLUICtrl::hasFocus of the panel: libcrystalfrost: its only focusable control is the URL editor
        private static bool hasFocus() => sHasFocus;

        private static void close()
        {
            resetZoomLevel(true);
            MediaNative.Op(JsonValue.Object().Set("op", "clear_focus"));    // LLViewerMediaFocus::clearFocus()
            setPanelVisible(false);
        }

        // resetZoomLevel / nextZoomLevel are native (LLViewerMediaFocus keeps the panel's zoom)
        private static void resetZoomLevel(bool reset_camera)
        {
            MediaNative.Op(JsonValue.Object().Set("op", "zoom").Set("what", reset_camera ? "reset" : "unzoom"));
        }

        private static void nextZoomLevel()
        {
            MediaNative.Op(JsonValue.Object().Set("op", "zoom").Set("what", "next"));
        }

        private static void setCurrentURL()
        {
            if (mCurrentURL != "about:blank")
            {
                mAddressText = mCurrentURL;
                mAddressRev++;
            }
        }

        private static bool shouldVolumeSliderBeVisible() => mVolumeSliderVisible > 0;

        private static bool isZoomDistExceeding()
        {
            // (gAgentCamera.getCameraPositionGlobal() - mZoomedCameraPos).normalize() >= EXCEEDING_ZOOM_DISTANCE
            if (MediaService.Snapshot == null) return false;
            LLVector3d cam = MediaService.Snapshot.CameraPosGlobal;
            double dx = cam.X - mZoomedCameraPos.X, dy = cam.Y - mZoomedCameraPos.Y, dz = cam.Z - mZoomedCameraPos.Z;
            return Math.Sqrt(dx * dx + dy * dy + dz * dz) >= EXCEEDING_ZOOM_DISTANCE;
        }

        private static void clearFaceOnFade()
        {
            if (mClearFaceOnFade)
            {
                // Hiding this object makes scroll events go missing after it fades out
                // (see DEV-41755 for a full description of the train wreck).
                // Only hide the controls when we're untargeting.
                setPanelVisible(false);

                mClearFaceOnFade = false;
                mVolumeSliderVisible = 0;
                mTargetImplID = LLUUID.Null;
                mTargetObjectID = LLUUID.Null;
                mTargetObjectFace = 0;
            }
        }

        // CF-PORT-NEXT(MEDIA): onMouselookModeIn (gAgent's mouselook-in callback: LLViewerMediaFocus::clearHover and
        // mHideImmediately) needs the agent's mouselook signal in the media bridge

        // ---- the handlers (MediaCtrl.*) ---------------------------------------------------------------------------

        private static void OnInput(string action, JsonValue f)
        {
            string name = f["name"].AsString() ?? "";
            switch (action)
            {
                case "button":
                    // a click goes through handleMouseDown / handleMouseUp first: the inactivity timer restarts
                    mInactivityTimer.start();
                    switch (name)
                    {
                        case "close_btn": close(); break;               // MediaCtrl.Close
                        case "back_btn": onClickBack(); break;
                        case "fwd_btn": onClickForward(); break;
                        case "home_btn": onClickHome(); break;
                        case "stop_btn": onClickStop(); break;
                        case "media_stop_btn": onClickMediaStop(); break;
                        case "reload_btn": onClickReload(); break;
                        case "play_btn": onClickPlay(); break;
                        case "pause_btn": onClickPause(); break;
                        case "new_window_btn": onClickOpen(); break;
                        case "zoom_frame_btn": onClickZoom(); break;
                        case "skip_back_btn": onClickSkipBack(); break;
                        case "skip_forward_btn": onClickSkipForward(); break;
                        case "media_mute_button": onToggleMute(); break;
                    }
                    break;
                case "commit":
                    mInactivityTimer.start();
                    if (name == "media_address_url")
                    {
                        mAddressText = f["text"].AsString() ?? "";
                        onCommitURL();
                    }
                    else if (name == "volume_slider")
                    {
                        mVolumeSliderValue = (float)f["value"].AsDouble();
                        onCommitVolumeSlider();
                    }
                    else if (name == "media_play_slider")
                    {
                        // slider_bar has no commit callback: the value is read on mouse up
                        mPlaySliderValue = (float)f["value"].AsDouble();
                    }
                    break;
                case "edit":
                    if (name == "media_address_url")
                    {
                        mAddressText = f["text"].AsString() ?? "";
                    }
                    break;
                case "slider_down":
                    mInactivityTimer.start();
                    mPlaySliderValue = (float)f["value"].AsDouble();
                    onMediaPlaySliderCtrlMouseDown();
                    break;
                case "slider_up":
                    mInactivityTimer.start();
                    mPlaySliderValue = (float)f["value"].AsDouble();
                    onMediaPlaySliderCtrlMouseUp();
                    break;
                case "volume_hover":
                    if (f["hover"].AsBool()) showVolumeSlider();
                    else hideVolumeSlider();
                    break;
                case "url_focus":
                    onInputURL();
                    break;
                case "pointer":
                    // handleMouseDown / handleMouseUp / handleScrollWheel / handleKeyHere
                    mInactivityTimer.start();
                    break;
            }
            Publish();
        }

        private static void onClickBack()
        {
            focusOnTarget();
            getTargetMediaImpl()?.navigateBack();
        }

        private static void onClickForward()
        {
            focusOnTarget();
            getTargetMediaImpl()?.navigateForward();
        }

        private static void onClickHome()
        {
            focusOnTarget();
            getTargetMediaImpl()?.navigateHome();
        }

        private static void onClickOpen()
        {
            LLViewerMediaImpl impl = getTargetMediaImpl();
            if (impl != null)
            {
                // LLWeb::loadURL runs natively (op load_url)
                MediaNative.Op(JsonValue.Object().Set("op", "load_url").Set("url", impl.getCurrentMediaURL() ?? ""));
            }
        }

        private static void onClickReload()
        {
            focusOnTarget();
            getTargetMediaImpl()?.navigateReload();
        }

        private static void onClickPlay()
        {
            focusOnTarget();
            getTargetMediaImpl()?.play();
        }

        private static void onClickPause()
        {
            focusOnTarget();
            getTargetMediaImpl()?.pause();
        }

        private static void onClickStop()
        {
            focusOnTarget();
            getTargetMediaImpl()?.navigateStop();
        }

        private static void onClickMediaStop()
        {
            focusOnTarget();
            getTargetMediaImpl()?.stop();
        }

        private static void onClickSkipBack()
        {
            focusOnTarget();
            getTargetMediaImpl()?.skipBack(kSkipStep);
        }

        private static void onClickSkipForward()
        {
            focusOnTarget();
            getTargetMediaImpl()?.skipForward(kSkipStep);
        }

        private static void onClickZoom()
        {
            focusOnTarget();

            if (mCurrentZoom == ZOOM_NONE)
            {
                // nextZoomLevel: the native side refuses HUD attachments and steps the level
                nextZoomLevel();
            }
        }

        private static void onCommitURL()
        {
            focusOnTarget();

            string url = mAddressText;
            LLViewerMediaImpl impl = getTargetMediaImpl();
            if (impl != null && !string.IsNullOrEmpty(url))
            {
                impl.navigateTo(url, "", true);

                // Make sure keyboard focus is set to the media focus object.
                // libcrystalfrost: the renderer drops its text field's focus, which gives the keys back to the media
                mReleaseFocus++;
            }
            mPauseFadeout = false;
            mFadeTimer.start();
        }

        private static void onInputURL()
        {
            focusOnTarget();

            mPauseFadeout = true;
            mFadeTimer.stop();
            mFadeTimer.reset();
        }

        private static void onMediaPlaySliderCtrlMouseDown()
        {
            mMediaPlaySliderCtrlMouseDownValue = mPlaySliderValue;

            mUpdateSlider = false;
        }

        private static void onMediaPlaySliderCtrlMouseUp()
        {
            double cur_value = mPlaySliderValue;

            if (mMediaPlaySliderCtrlMouseDownValue != cur_value)
            {
                focusOnTarget();

                LLViewerMediaImpl media_impl = getTargetMediaImpl();
                if (media_impl != null)
                {
                    if (cur_value <= 0.0)
                    {
                        media_impl.stop();
                    }
                    else
                    {
                        media_impl.seek((float)(cur_value * mMovieDuration));
                    }
                }

                mUpdateSlider = true;
            }
        }

        private static void onCommitVolumeSlider()
        {
            focusOnTarget();

            getTargetMediaImpl()?.setVolume(mVolumeSliderValue);
        }

        private static void onToggleMute()
        {
            focusOnTarget();

            LLViewerMediaImpl media_impl = getTargetMediaImpl();
            if (media_impl != null)
            {
                float volume = media_impl.getVolume();

                if (volume > 0.0)
                {
                    media_impl.setVolume(0.0f);
                }
                else if (mVolumeSliderValue == 0.0f)
                {
                    media_impl.setVolume(1.0f);
                    mVolumeSliderValue = 1.0f;
                }
                else
                {
                    media_impl.setVolume(mVolumeSliderValue);
                }
            }
        }

        // CF-CUT(MEDIA): onCommitVolumeUp / onCommitVolumeDown (MediaCtrl.CommitVolumeUp/Down) are bound by nothing in
        // panel_prim_media_controls.xml

        private static void showVolumeSlider() => mVolumeSliderVisible++;

        private static void hideVolumeSlider() => mVolumeSliderVisible--;

        // ---- publishing -------------------------------------------------------------------------------------------

        private static void Publish()
        {
            // the controls' own values (llui keeps them in the widgets)
            W("volume_slider").Set("value", mVolumeSliderValue);
            // the slider's own enabled state, inside its panel's (isInEnabledChain)
            JsonValue playPanel = W("media_play_position");
            bool playPanelEnabled = !playPanel.Has("enabled") || playPanel["enabled"].AsBool();
            W("media_play_slider").Set("value", mPlaySliderValue).Set("enabled", mPlaySliderEnabled && playPanelEnabled);
            W("media_mute_button").Set("toggled", mMuteToggle);
            W("media_address_url").Set("text", mAddressText).Set("rev", mAddressRev);
            W("media_progress_bar").Set("value", mProgressValue);

            string widgets = JsonValue.Object().Set("widgets", sWidgets).ToString();
            if (widgets != sLastWidgets)
            {
                sLastWidgets = widgets;
                sVersion++;
            }

            MediaObject objectp = getTargetObject();
            LLMediaEntry media_data = objectp?.getTEMediaData(mTargetObjectFace);
            bool shapeMatches = mShapeObjectID == mTargetObjectID && mShapeFace == mTargetObjectFace;
            sCurrent = new State
            {
                Visible = mVisible,
                Version = sVersion,
                Widgets = sLastWidgets,
                Corners = shapeMatches ? mCorners : null,
                IsHud = mShapeIsHud,
                DrawBackground = objectp == null || media_data == null ||
                                 objectp.hasMediaPermission(media_data, MediaObject.MediaPermType.MEDIA_PERM_CONTROL),
                FadeStart = mFadeTimer.getStarted() ? mFadeTimer.StartStamp : 0,
                FadeTime = mControlFadeTime,
                ReleaseFocus = mReleaseFocus,
                ObjectId = mTargetObjectID,
                Face = mTargetObjectFace,
            };
        }

        // ---- updateShape's placement and draw()'s background area (pure; the renderer calls them) ----------------

        /// <summary>The layout numbers updateShape reads from the panel's views.</summary>
        public struct ShapeMetrics
        {
            /// <summary>mMediaControlsStack height less mVolumeSliderCtrl height.</summary>
            public int ControlsHeight;
            public int LeftBookendWidth;
            public int RightBookendWidth;
            public int VolumeSliderHeight;
        }

        /// <summary>
        /// LLPanelPrimMediaControls::updateShape, "Calculate position and shape of the controls", verbatim from the
        /// projection on: the face's 8 corners (24 floats) through <paramref name="mat"/> (column-major 4x4, the
        /// corners' frame to OpenGL clip space: Firestorm's get_current_projection() * get_current_modelview(), or the
        /// HUD matrices), the screen-space bounding box to pixels in <paramref name="window_rect"/>
        /// (getWorldViewRectScaled: scaled UI pixels, GL convention, origin at the bottom left), then grown by the
        /// controls' height, kept on screen and clamped to the minimum size. The result is the panel's rect in the
        /// same coordinates (its parent, the HUD view, covers the window: screenRectToLocal is the identity).
        /// </summary>
        public static LLRect ComputeShape(float[] corners, float[] mat, LLRect window_rect, ShapeMetrics m)
        {
            // LLVector3 min = LLVector3(1,1,1); max = LLVector3(-1,-1,-1)
            float minX = 1f, minY = 1f, minZ = 1f, maxX = -1f, maxY = -1f, maxZ = -1f;
            if (corners != null)
            {
                for (int i = 0; i + 2 < corners.Length; i += 3)
                {
                    // project silhouette vertices into screen space (mul_mat4_vec3: divides by w)
                    float x = corners[i], y = corners[i + 1], z = corners[i + 2];
                    float cx = mat[0] * x + mat[4] * y + mat[8] * z + mat[12];
                    float cy = mat[1] * x + mat[5] * y + mat[9] * z + mat[13];
                    float cz = mat[2] * x + mat[6] * y + mat[10] * z + mat[14];
                    float w = mat[3] * x + mat[7] * y + mat[11] * z + mat[15];
                    cx /= w; cy /= w; cz /= w;

                    // add to screenspace bounding box (update_min_max)
                    minX = Math.Min(minX, cx); minY = Math.Min(minY, cy); minZ = Math.Min(minZ, cz);
                    maxX = Math.Max(maxX, cx); maxY = Math.Max(maxY, cy); maxZ = Math.Max(maxZ, cz);
                }
            }

            // convert screenspace bbox to pixels (in screen coords)
            int screen_min_x = LLMath.Round(window_rect.Left + window_rect.Width * (minX + 1f) * 0.5f);
            int screen_min_y = LLMath.Round(window_rect.Bottom + window_rect.Height * (minY + 1f) * 0.5f);
            int screen_max_x = LLMath.Round(window_rect.Left + window_rect.Width * (maxX + 1f) * 0.5f);
            int screen_max_y = LLMath.Round(window_rect.Bottom + window_rect.Height * (maxY + 1f) * 0.5f);

            // grow panel so that screenspace bounding box fits inside "media_region" element of panel
            var media_panel_rect = new LLRect(screen_min_x, screen_max_y, screen_max_x, screen_min_y);
            media_panel_rect.Top += m.ControlsHeight;

            // keep all parts of panel on-screen
            // Area of the top of the world view to avoid putting the controls
            window_rect.Top -= kTopWorldViewAvoidZone;
            // Don't include "spacing" bookends on left & right of the media controls
            window_rect.Left -= m.LeftBookendWidth;
            window_rect.Right += m.RightBookendWidth;
            // Don't include the volume slider
            window_rect.Bottom -= m.VolumeSliderHeight;
            media_panel_rect.IntersectWith(window_rect);

            // clamp to minimum size, keeping rect inside window
            int centerX = (media_panel_rect.Left + media_panel_rect.Right) / 2;
            int centerY = (media_panel_rect.Top + media_panel_rect.Bottom) / 2;
            // Shrink screen rect by min width and height, to ensure containment
            window_rect.Stretch(-kMinWidth / 2, -kMinHeight / 2);
            centerX = LLMath.Clamp(centerX, window_rect.Left, window_rect.Right);
            centerY = LLMath.Clamp(centerY, window_rect.Bottom, window_rect.Top);
            int width = Math.Max(kMinWidth, media_panel_rect.Width);
            int height = Math.Max(kMinHeight, media_panel_rect.Height);
            // LLRect::setCenterAndSize
            int left = centerX - width / 2;
            int bottom = centerY - height / 2;
            return new LLRect(left, bottom + height, left + width, bottom);
        }

        /// <summary>
        /// draw(): the control background's rect in the panel (controls_bg_area), from the controls stack's rect
        /// after updateLayout and its panel spacing.
        /// </summary>
        public static LLRect ControlsBackgroundArea(LLRect stackRect, int panelSpacing, ShapeMetrics m)
        {
            // adjust for layout stack spacing
            int space = panelSpacing + 2;
            LLRect controls_bg_area = stackRect;

            controls_bg_area.Top += space + 2;

            // adjust to ignore space from volume slider
            controls_bg_area.Bottom += m.VolumeSliderHeight;

            // adjust to ignore space from left bookend padding
            controls_bg_area.Left += m.LeftBookendWidth - space;

            // ignore space from right bookend padding
            controls_bg_area.Right -= m.RightBookendWidth - space - 2;
            return controls_bg_area;
        }
    }
}
