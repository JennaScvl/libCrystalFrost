// libcrystalfrost - newview/llviewerparcelmedia.{h,cpp} ported to C#, the media half: LLViewerParcelMedia::update /
// play / stop / pause / start / seek / focus / getStatus / getMimeType / getURL / getName / getParcelMedia, the
// ParcelMediaCommandMessage and ParcelMediaUpdate handlers, sendMediaNavigateMessage, handleMediaEvent, the FS media
// URL filter (filterMediaUrl) and its notification callbacks (callback_play_media, callback_enable_media_filter,
// callback_media_alert / callback_media_alert2 / callback_media_alert_single). Also the two classes it drives:
// newview/llviewerparcelmediaautoplay.cpp (LLViewerParcelMediaAutoPlay) and newview/llviewerparcelaskplay.cpp
// (LLViewerParcelAskPlay), plus the LLParcel media fields it reads.
// The audio half (filterAudioUrl and its callbacks) runs on the parcel music thread (unity/Runtime/Audio/MediaFilter.cs);
// the domain list both halves use is MediaFilterDomainList.
//
// Everything here runs on the media thread (MediaService).
// CF-DEVIATION: LLViewerParcelMgr lives in the library. The agent parcel comes from the media bridge snapshot
// ("agent_parcel"); processParcelProperties' LLViewerParcelMedia::update(parcel) is called when the snapshot's agent
// parcel (or the agent's region) changed (OnSnapshot). The UDP messages arrive through the teleport worker (the generic
// message API's one consumer), which hands them to MediaService.OnParcelMediaMessage.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Security;
using System.Text;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>
    /// The LLParcel media fields LLViewerParcelMedia reads and writes (llinventory/llparcel.h), filled from the bridge
    /// snapshot's agent_parcel. `mCurrentMedia = *parcel` is a copy().
    /// </summary>
    public sealed class LLParcel
    {
        private int mLocalID;
        private string mMediaURL = "";
        private string mMediaDesc = "";
        private string mMediaType = "";
        private LLUUID mMediaID;
        private int mMediaWidth;
        private int mMediaHeight;
        private byte mMediaAutoScale;
        private byte mMediaLoop;
        private string mMediaCurrentURL = "";
        private bool mMediaAllowNavigate;
        private float mMediaURLTimeout;
        private bool mMediaPreventCameraZoom;
        private string mMusicURL = "";
        private string mName = "";

        public static LLParcel FromSnapshot(JsonValue p)
        {
            return new LLParcel
            {
                mLocalID = p["local_id"].AsInt(),
                mMediaURL = p["media_url"].AsString() ?? "",
                mMediaDesc = p["media_desc"].AsString() ?? "",
                mMediaType = p["media_type"].AsString() ?? "",
                mMediaID = p["media_id"].AsUUID(),
                mMediaWidth = p["media_width"].AsInt(),
                mMediaHeight = p["media_height"].AsInt(),
                mMediaAutoScale = (byte)p["media_auto_scale"].AsInt(),
                mMediaLoop = (byte)p["media_loop"].AsInt(),
                mMediaCurrentURL = p["media_current_url"].AsString() ?? "",
                mMediaAllowNavigate = p["media_allow_navigate"].AsBool(),
                mMediaURLTimeout = (float)p["media_url_timeout"].AsDouble(),
                mMediaPreventCameraZoom = p["media_prevent_camera_zoom"].AsBool(),
                mMusicURL = p["music_url"].AsString() ?? "",
                mName = p["name"].AsString() ?? "",
            };
        }

        public LLParcel copy() => (LLParcel)MemberwiseClone();

        public int getLocalID() => mLocalID;
        public string getMediaURL() => mMediaURL;
        public string getMediaDesc() => mMediaDesc;
        public string getMediaType() => mMediaType;
        public LLUUID getMediaID() => mMediaID;
        public int getMediaWidth() => mMediaWidth;
        public int getMediaHeight() => mMediaHeight;
        public byte getMediaAutoScale() => mMediaAutoScale;
        public byte getMediaLoop() => mMediaLoop;
        public string getMediaCurrentURL() => mMediaCurrentURL;
        public bool getMediaAllowNavigate() => mMediaAllowNavigate;
        public float getMediaURLTimeout() => mMediaURLTimeout;
        public bool getMediaPreventCameraZoom() => mMediaPreventCameraZoom;
        public string getMusicURL() => mMusicURL;
        public string getName() => mName;

        public void setMediaURL(string url) => mMediaURL = url ?? "";
        public void setMediaType(string type) => mMediaType = type ?? "";
        public void setMediaID(LLUUID id) => mMediaID = id;
        public void setMediaWidth(int width) => mMediaWidth = width;
        public void setMediaHeight(int height) => mMediaHeight = height;
        public void setMediaAutoScale(byte scale) => mMediaAutoScale = scale;
        public void setMediaLoop(byte loop) => mMediaLoop = loop;
    }

    // This class understands land parcels, network traffic, LSL media
    // transport commands, and talks to the LLViewerMedia class to actually
    // do playback.  It allows us to remove code from LLViewerParcelMgr.
    public sealed class LLViewerParcelMedia : ILLViewerMediaObserver
    {
        // indra_constants.h
        public const uint PARCEL_MEDIA_COMMAND_STOP = 0;
        public const uint PARCEL_MEDIA_COMMAND_PAUSE = 1;
        public const uint PARCEL_MEDIA_COMMAND_PLAY = 2;
        public const uint PARCEL_MEDIA_COMMAND_LOOP = 3;
        public const uint PARCEL_MEDIA_COMMAND_TEXTURE = 4;
        public const uint PARCEL_MEDIA_COMMAND_URL = 5;
        public const uint PARCEL_MEDIA_COMMAND_TIME = 6;
        public const uint PARCEL_MEDIA_COMMAND_AGENT = 7;
        public const uint PARCEL_MEDIA_COMMAND_UNLOAD = 8;
        public const uint PARCEL_MEDIA_COMMAND_AUTO_ALIGN = 9;
        public const uint PARCEL_MEDIA_COMMAND_TYPE = 10;
        public const uint PARCEL_MEDIA_COMMAND_SIZE = 11;
        public const uint PARCEL_MEDIA_COMMAND_DESC = 12;
        public const uint PARCEL_MEDIA_COMMAND_LOOP_SET = 13;

        // llcorehttputil / httpcommon: HTTP_CONTENT_TEXT_HTML
        private const string HTTP_CONTENT_TEXT_HTML = "text/html";

        private static LLViewerParcelMedia sInstance;
        public static LLViewerParcelMedia getInstance() => sInstance ?? (sInstance = new LLViewerParcelMedia());
        public static bool instanceExists() => sInstance != null;

        private static MediaSettings gSavedSettings => MediaService.gSavedSettings;
        private static MediaSnapshot Snapshot => MediaService.Snapshot;

        public int mMediaParcelLocalID;
        // CF-DEVIATION: the region's id is not in the media snapshot; the region key (RegionKey()) stands in for it.
        public string mMediaRegionID = "";
        // HACK: this will change with Media on a Prim
        public LLViewerMediaImpl mMediaImpl;
        public string mMediaLastURL = "";
        public bool mMediaLastActionPlay;
        public bool mMediaReFilter;

        // CF-DEVIATION: the audio half's alert flag, music queue and audio state live on the parcel music thread
        // (Audio/MediaFilter.cs); this half has its own alert flag and media / command queues, so a media alert and an
        // audio alert can be up together and neither half's answer drains the other's queue.
        public bool mMediaFilterAlertActive;

        public LLParcel mQueuedMedia = new LLParcel();
        public LLParcel mCurrentMedia = new LLParcel();
        public LLParcel mCurrentAlertMedia = new LLParcel();
        public bool mMediaQueueEmpty = true;
        public uint mMediaCommandQueue;
        public float mMediaCommandTime;

        private bool mListLoaded;

        private LLViewerParcelMedia()
        {
            // msg->setHandlerFunc("ParcelMediaCommandMessage" / "ParcelMediaUpdate"): the teleport worker subscribes
            // to both and forwards them (MediaService.OnParcelMediaMessage).

            // LLViewerParcelMediaAutoPlay will regularly check and autoplay media,
            // might be good idea to just integrate it into LLViewerParcelMedia
            LLViewerParcelMediaAutoPlay.getInstance();

            // loadDomainFilterList(): CF-DEVIATION: on first use, once the agent snapshot names the settings folder
            // (EnsureListLoaded).
        }

        // ~LLViewerParcelMedia: "This needs to be destroyed before global destructor time." mMediaImpl = NULL;
        // CF-DEVIATION: called when the media thread stops or a new session starts (Firestorm exits on logout).
        internal static void ResetInstance()
        {
            if (sInstance != null)
            {
                sInstance.ReleaseImpl();
            }
            sInstance = null;
            LLViewerParcelMediaAutoPlay.ResetInstance();
            LLViewerParcelAskPlay.ResetInstance();
            sLastParcelKey = null;
            sAgentParcel = null;
        }

        private void EnsureListLoaded()
        {
            if (mListLoaded || gSavedSettings.PerAccountDir.Length == 0) return;
            mListLoaded = true;
            loadDomainFilterList();
        }

        // ---- LLViewerParcelMgr's part (the library's; seen through the bridge snapshot) ----

        private static LLParcel sAgentParcel;
        private static string sLastParcelKey;
        private static LLUUID sLastAgentId;

        /// <summary>LLViewerParcelMgr::getInstance()->getAgentParcel() (null when the snapshot has none).</summary>
        public static LLParcel getAgentParcel() => sAgentParcel;

        /// <summary>gAgent.getRegion()->getRegionID(): the region's id when the snapshot carries it, else its handle.</summary>
        public static string RegionKey()
        {
            // CF-PORT-NEXT(MEDIA): the media snapshot has the agent region's handle only; read "agent_region_id"
            // when the library adds it.
            string id = Snapshot.Root["agent_region_id"].AsString();
            return !string.IsNullOrEmpty(id) ? id : Snapshot.AgentRegion;
        }

        /// <summary>gAgent.getRegion() != NULL.</summary>
        public static bool HasAgentRegion() => !string.IsNullOrEmpty(Snapshot.AgentRegion);

        /// <summary>
        /// llviewerparcelmgr.cpp processParcelProperties, the agent parcel's "Check for video" block. CF-DEVIATION: the
        /// library processes ParcelProperties; this runs each media tick and calls update(parcel) when the snapshot's
        /// agent parcel (any of its fields) or the agent's region changed since the last call.
        /// </summary>
        internal static void OnSnapshot()
        {
            // CF-DEVIATION: Firestorm exits on logout; a new agent (a new session) starts with fresh parcel media state.
            LLUUID agent = Snapshot.AgentId;
            if (agent != sLastAgentId)
            {
                bool hadAgent = sLastAgentId.notNull();
                sLastAgentId = agent;
                if (hadAgent) ResetInstance();
            }

            JsonValue ap = Snapshot.Root["agent_parcel"];
            string key = (ap.IsObject ? ap.ToString() : "null") + "|" + RegionKey();
            if (key == sLastParcelKey) return;
            sLastParcelKey = key;
            sAgentParcel = ap.IsObject ? LLParcel.FromSnapshot(ap) : null;

            // Check for video
            getInstance().update(sAgentParcel);

            // Then check for music: the parcel music thread's (ParcelMusic.cs). Its LLViewerParcelAskPlay::
            // cancelNotification() calls are made here. CF-DEVIATION: on every agent parcel change (the
            // agent_parcel_update / MediaTentativeAutoPlay gate and the gAudiop test are the music thread's).
            LLViewerParcelAskPlay.getInstance().cancelNotification();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void update(LLParcel parcel)
        {
            if (/*LLViewerMedia::hasMedia()*/ true)
            {
                // we have a player
                if (parcel != null)
                {
                    if (!HasAgentRegion())
                    {
                        mMediaRegionID = "";
                        stop();
                        // LL_DEBUGS("Media") << "no agent region, bailing out."
                        return;
                    }

                    // we're in a parcel
                    int parcelid = parcel.getLocalID();

                    string regionid = RegionKey();
                    bool location_changed = false;
                    if (parcelid != mMediaParcelLocalID || regionid != mMediaRegionID)
                    {
                        // LL_DEBUGS("Media") << "New parcel, parcel id = " << parcelid << ", region id = " << regionid
                        mMediaParcelLocalID = parcelid;
                        mMediaRegionID = regionid;
                        location_changed = true;
                    }

                    string mediaUrl = parcel.getMediaURL();
                    string mediaCurrentUrl = parcel.getMediaCurrentURL();

                    // First use warning
                    // CF-PORT-NEXT(MEDIA): the agent snapshot does not publish gWarningSettings' FirstStreamingVideo; until
                    // it does it reads false (no first use prompt) rather than asking on every session.
                    if (mediaUrl.Length != 0 && gSavedSettings.getWarningBOOL("FirstStreamingVideo", false))
                    {
                        AddNotification("ParcelCanPlayMedia", JsonValue.Object(), null,
                            (n, r) => callback_play_media(r, parcel));
                        return;
                    }

                    // if we have a current (link sharing) url, use it instead
                    if (mediaCurrentUrl != "" && parcel.getMediaType() == HTTP_CONTENT_TEXT_HTML)
                    {
                        mediaUrl = mediaCurrentUrl;
                    }

                    mediaUrl = LLStringUtilTrim(mediaUrl);

                    // If no parcel media is playing, nothing left to do
                    if (mMediaImpl == null)
                    {
                        // media will be autoplayed by LLViewerParcelMediaAutoPlay
                        return;
                    }

                    // Media is playing...has something changed?
                    else if ((mMediaImpl.getMediaURL() != mediaUrl)
                        || (mMediaImpl.getMediaTextureID() != parcel.getMediaID())
                        || (mMediaImpl.getMimeType() != parcel.getMediaType()))
                    {
                        // Only play if the media types are the same and parcel stays same.
                        if (mMediaImpl.getMimeType() == parcel.getMediaType()
                            && !location_changed)
                        {
                            if (gSavedSettings.getBOOL("MediaEnableFilter"))
                            {
                                MediaLog.Info("Media", "Filtering media URL.");
                                filterMediaUrl(parcel);
                            }
                            else
                            {
                                play(parcel);
                            }
                        }

                        else
                        {
                            stop();
                        }
                    }
                }
                else
                {
                    stop();
                }
            }
        }

        // LLStringUtil::trim: strips leading / trailing whitespace (isspace)
        private static string LLStringUtilTrim(string s) => (s ?? string.Empty).Trim(' ', '\t', '\n', '\v', '\f', '\r');

        // static
        public void play(LLParcel parcel)
        {
            MediaLog.Info("Media", "LLViewerParcelMedia::play");

            if (parcel == null) return;

            if (!gSavedSettings.getBOOL("AudioStreamingMedia"))
                return;

            string media_url = parcel.getMediaURL();
            string media_current_url = parcel.getMediaCurrentURL();
            string mime_type = parcel.getMediaType();
            LLUUID placeholder_texture_id = parcel.getMediaID();
            byte media_auto_scale = parcel.getMediaAutoScale();
            byte media_loop = parcel.getMediaLoop();
            int media_width = parcel.getMediaWidth();
            int media_height = parcel.getMediaHeight();

            if (mMediaImpl != null)
            {
                // If the url and mime type are the same, call play again
                if (mMediaImpl.getMediaURL() == media_url
                    && mMediaImpl.getMimeType() == mime_type
                    && mMediaImpl.getMediaTextureID() == placeholder_texture_id)
                {
                    // LL_DEBUGS("Media") << "playing with existing url " << media_url

                    mMediaImpl.play();
                }
                // Else if the texture id's are the same, navigate and rediscover type
                // MBW -- This causes other state from the previous parcel (texture size, autoscale, and looping) to get re-used incorrectly.
                // It's also not really necessary -- just creating a new instance is fine.
//              else if(mMediaImpl->getMediaTextureID() == placeholder_texture_id)
//              {
//                  mMediaImpl->navigateTo(media_url, mime_type, true);
//              }
                else
                {
                    // Since the texture id is different, we need to generate a new impl

                    // Delete the old one first so they don't fight over the texture.
                    ReleaseImpl();

                    // A new impl will be created below.
                }
            }

            // Don't ever try to play if the media type is set to "none/none"
            if (!string.Equals(mime_type, LLMIMETypes.getDefaultMimeType(), StringComparison.OrdinalIgnoreCase))
            {
                if (mMediaImpl == null)
                {
                    // LL_DEBUGS("Media") << "new media impl with mime type " << mime_type << ", url " << media_url

                    // There is no media impl, make a new one
                    // (the impl's texture id is the parcel's media id: the Unity host serves the plugin's texture under
                    // that id, which replaces it on every face using it - Firestorm's LLViewerMediaTexture swap)
                    mMediaImpl = LLViewerMedia.getInstance().newMediaImpl(
                        placeholder_texture_id,
                        media_width,
                        media_height,
                        media_auto_scale != 0,
                        media_loop != 0);
                    mMediaImpl.setIsParcelMedia(true);
                    mMediaImpl.navigateTo(media_url, mime_type, true);
                }

                //LLFirstUse::useMedia();

                LLViewerParcelMediaAutoPlay.playStarted();
            }
        }

        /// <summary>
        /// mMediaImpl = NULL. CF-DEVIATION: Firestorm's viewer_media_t refcount frees the impl when the last holder lets
        /// go; here the parcel flag is cleared and the impl destroyed when no object or UI holds it.
        /// </summary>
        private void ReleaseImpl()
        {
            LLViewerMediaImpl impl = mMediaImpl;
            mMediaImpl = null;
            if (impl == null) return;
            impl.setIsParcelMedia(false);
            if (impl.getObjectList().Count == 0 && !impl.getUsedInUI() && !impl.mHeldByUI)
            {
                impl.destroy();
            }
        }

        // static
        public void stop()
        {
            if (mMediaImpl == null)
            {
                return;
            }

            // We need to remove the media HUD if it is up.
            // CF-PORT-NEXT(MEDIA): LLViewerMediaFocus::getInstance()->clearFocus() (media focus is the native
            // LLViewerMediaFocus / MediaFocusInput's).

            // This will unload & kill the media instance.
            ReleaseImpl();
        }

        // static
        public void pause()
        {
            if (mMediaImpl == null)
            {
                return;
            }
            mMediaImpl.pause();
        }

        // static
        public void start()
        {
            if (mMediaImpl == null)
            {
                return;
            }
            mMediaImpl.start();

            //LLFirstUse::useMedia();

            LLViewerParcelMediaAutoPlay.playStarted();
        }

        // static
        public void seek(float time)
        {
            if (mMediaImpl == null)
            {
                return;
            }
            mMediaImpl.seek(time);
        }

        // static
        public void focus(bool focus)
        {
            // CF-DEVIATION: Firestorm dereferences a null impl here; this does nothing without one.
            mMediaImpl?.focus(focus);
        }

        // static
        public EMediaStatus getStatus()
        {
            EMediaStatus result = EMediaStatus.MEDIA_NONE;

            if (mMediaImpl != null && mMediaImpl.hasMedia())
            {
                result = mMediaImpl.getMediaPlugin().getStatus();
            }

            return result;
        }

        // static
        public string getMimeType()
        {
            return mMediaImpl != null ? mMediaImpl.getMimeType() : LLMIMETypes.getDefaultMimeType();
        }

        //static
        public string getURL()
        {
            string url = "";
            if (mMediaImpl != null)
                url = mMediaImpl.getMediaURL();

            // CF-DEVIATION: Firestorm always has an agent parcel; without one there is no parcel URL to fall back on.
            LLParcel agent_parcel = getAgentParcel();
            if (agent_parcel != null &&
                !string.Equals(agent_parcel.getMediaType(), LLMIMETypes.getDefaultMimeType(), StringComparison.OrdinalIgnoreCase))
            {
                if (string.IsNullOrEmpty(url))
                    url = agent_parcel.getMediaCurrentURL();

                if (string.IsNullOrEmpty(url))
                    url = agent_parcel.getMediaURL();
            }

            return url ?? "";
        }

        //static
        public string getName()
        {
            if (mMediaImpl != null)
                return mMediaImpl.getName();
            return "";
        }

        public LLViewerMediaImpl getParcelMedia()
        {
            return mMediaImpl;
        }

        public bool hasParcelMedia() => mMediaImpl != null;

        //////////////////////////////////////////////////////////////////////////////////////////
        private static JsonValue Field(JsonValue msg, string block, string field) => msg["blocks"][block][0][field];
        private static bool HasBlock(JsonValue msg, string block) => msg["blocks"][block].Count > 0;

        // static
        public static void parcelMediaCommandMessageHandler(JsonValue msg)
        {
            getInstance().processParcelMediaCommandMessage(msg);
        }

        private void processParcelMediaCommandMessage(JsonValue msg)
        {
            // extract the agent id
            //  LLUUID agent_id;
            //  msg->getUUID( agent_id );

            uint flags = Field(msg, "CommandBlock", "Flags").AsUInt();
            uint command = Field(msg, "CommandBlock", "Command").AsUInt();
            float time = (float)Field(msg, "CommandBlock", "Time").AsDouble();

            if ((flags & ((1u << (int)PARCEL_MEDIA_COMMAND_STOP)
                        | (1u << (int)PARCEL_MEDIA_COMMAND_PAUSE)
                        | (1u << (int)PARCEL_MEDIA_COMMAND_PLAY)
                        | (1u << (int)PARCEL_MEDIA_COMMAND_LOOP)
                        | (1u << (int)PARCEL_MEDIA_COMMAND_UNLOAD))) != 0)
            {
                // stop
                if (command == PARCEL_MEDIA_COMMAND_STOP)
                {
                    if (!mMediaFilterAlertActive)
                    {
                        stop();
                    }
                    else
                    {
                        MediaLog.Info("Media", "Queueing PARCEL_MEDIA_STOP command.");
                        mMediaCommandQueue = PARCEL_MEDIA_COMMAND_STOP;
                    }
                }
                else
                // pause
                if (command == PARCEL_MEDIA_COMMAND_PAUSE)
                {
                    if (!mMediaFilterAlertActive)
                    {
                        pause();
                    }
                    else
                    {
                        MediaLog.Info("Media", "Queueing PARCEL_MEDIA_PAUSE command.");
                        mMediaCommandQueue = PARCEL_MEDIA_COMMAND_PAUSE;
                    }
                }
                else
                // play
                if ((command == PARCEL_MEDIA_COMMAND_PLAY) ||
                    (command == PARCEL_MEDIA_COMMAND_LOOP))
                {
                    if (getStatus() == EMediaStatus.MEDIA_PAUSED)
                    {
                        start();
                    }
                    else
                    {
                        //AO: Disallow scripted media option
                        if ((!gSavedSettings.getBOOL("PermAllowScriptedMedia")) && (!gSavedSettings.getBOOL("TempAllowScriptedMedia")))
                        {
                            MediaLog.Info("Media", "Disallowing scripted media.");
                        }
                        else
                        {
                            LLParcel parcel = getAgentParcel();
                            if (gSavedSettings.getBOOL("MediaEnableFilter"))
                            {
                                MediaLog.Info("Media", "PARCEL_MEDIA_COMMAND_PLAY: Filtering media URL.");
                                filterMediaUrl(parcel);
                            }
                            else
                            {
                                play(parcel);
                            }
                        }
                    }
                }
                else
                // unload
                if (command == PARCEL_MEDIA_COMMAND_UNLOAD)
                {
                    if (!mMediaFilterAlertActive)
                    {
                        stop();
                    }
                    else
                    {
                        MediaLog.Info("Media", "Queueing PARCEL_MEDIA_UNLOAD command.");
                        mMediaCommandQueue = PARCEL_MEDIA_COMMAND_UNLOAD;
                    }
                }
            }

            if ((flags & (1u << (int)PARCEL_MEDIA_COMMAND_TIME)) != 0)
            {
                if (mMediaImpl == null)
                {
                    //AO: Disallow scripted media option
                    if ((!gSavedSettings.getBOOL("PermAllowScriptedMedia")) && (!gSavedSettings.getBOOL("TempAllowScriptedMedia")))
                    {
                        MediaLog.Info("Media", "Disallowing scripted media.");
                    }
                    else
                    {
                        LLParcel parcel = getAgentParcel();
                        if (gSavedSettings.getBOOL("MediaEnableFilter"))
                        {
                            MediaLog.Info("Media", "PARCEL_MEDIA_COMMAND_TIME: Filtering media URL.");
                            filterMediaUrl(parcel);
                        }
                        else
                        {
                            play(parcel);
                        }
                    }
                }
                if (!mMediaFilterAlertActive)
                {
                    seek(time);
                }
                else
                {
                    MediaLog.Info("Media", "Queueing PARCEL_MEDIA_TIME command.");
                    mMediaCommandQueue = PARCEL_MEDIA_COMMAND_TIME;
                    mMediaCommandTime = time;
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        // static
        public static void parcelMediaUpdateHandler(JsonValue msg)
        {
            getInstance().processParcelMediaUpdate(msg);
        }

        private void processParcelMediaUpdate(JsonValue msg)
        {
            LLUUID media_id;
            string media_url;
            string media_type = "";
            int media_width = 0;
            int media_height = 0;
            byte media_auto_scale = 0;
            byte media_loop = 0;

            media_id = Field(msg, "DataBlock", "MediaID").AsUUID();
            media_url = Field(msg, "DataBlock", "MediaURL").AsString() ?? "";
            media_auto_scale = (byte)Field(msg, "DataBlock", "MediaAutoScale").AsInt();

            if (HasBlock(msg, "DataBlockExtended")) // do we have the extended data?
            {
                media_type = Field(msg, "DataBlockExtended", "MediaType").AsString() ?? "";
                media_loop = (byte)Field(msg, "DataBlockExtended", "MediaLoop").AsInt();
                media_width = Field(msg, "DataBlockExtended", "MediaWidth").AsInt();
                media_height = Field(msg, "DataBlockExtended", "MediaHeight").AsInt();
            }

            LLParcel parcel = getAgentParcel();
            if (parcel != null)
            {
                bool same = ((parcel.getMediaURL() == media_url) &&
                             (parcel.getMediaType() == media_type) &&
                             (parcel.getMediaID() == media_id) &&
                             (parcel.getMediaWidth() == media_width) &&
                             (parcel.getMediaHeight() == media_height) &&
                             (parcel.getMediaAutoScale() == media_auto_scale) &&
                             (parcel.getMediaLoop() == media_loop));

                if (!same)
                {
                    // temporarily store these new values in the parcel
                    // CF-DEVIATION: in the C# copy of the agent parcel (the library's LLParcel keeps its values);
                    // the next ParcelProperties (a snapshot change) replaces them, as it does in Firestorm.
                    parcel.setMediaURL(media_url);
                    parcel.setMediaType(media_type);
                    parcel.setMediaID(media_id);
                    parcel.setMediaWidth(media_width);
                    parcel.setMediaHeight(media_height);
                    parcel.setMediaAutoScale(media_auto_scale);
                    parcel.setMediaLoop(media_loop);

                    if (mMediaImpl != null)
                    {
                        if (gSavedSettings.getBOOL("MediaEnableFilter"))
                        {
                            MediaLog.Info("Media", "Parcel media changed. Filtering media URL.");
                            filterMediaUrl(parcel);
                        }
                        else
                        {
                            play(parcel);
                        }
                    }
                }
            }
        }

        // Static
        /////////////////////////////////////////////////////////////////////////////////////////
        // *TODO: I can not find any active code where this method is called...
        public void sendMediaNavigateMessage(string url)
        {
            // CF-PORT-NEXT(MEDIA): the media snapshot's regions carry ObjectMedia / ObjectMediaNavigate only; the
            // ParcelNavigateMedia capability reads "" (and this warns) until the library adds it.
            string region_url = Snapshot.GetCapability(Snapshot.AgentRegion, "ParcelNavigateMedia");
            if (region_url.Length != 0)
            {
                // send navigate event to sim for link sharing
                LLParcel agent_parcel = getAgentParcel();
                JsonValue body = JsonValue.Object()
                    .Set("agent-id", Snapshot.AgentId)
                    .Set("local-id", agent_parcel != null ? agent_parcel.getLocalID() : 0)
                    .Set("url", url ?? "");

                MediaHttp.Post(region_url, body, (ok, status, message, result) =>
                {
                    if (ok) MediaLog.Info("Media", "Media Navigation sent to sim.");
                    else MediaLog.Warn("Media", "Media Navigation failed to send to sim.");
                });
            }
            else
            {
                MediaLog.Warn("Media", "can't get ParcelNavigateMedia capability");
            }
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        // inherited from LLViewerMediaObserver
        // virtual
        public void handleMediaEvent(IMediaPlugin self, EMediaEvent ev)
        {
            // Every case is an LL_DEBUGS("Media") line in Firestorm (debug logging, off here: CF-DEVIATION, the
            // plugin's detail strings are not read).
            switch (ev)
            {
                case EMediaEvent.MEDIA_EVENT_DEBUG_MESSAGE:
                case EMediaEvent.MEDIA_EVENT_CONTENT_UPDATED:
                case EMediaEvent.MEDIA_EVENT_TIME_DURATION_UPDATED:
                case EMediaEvent.MEDIA_EVENT_SIZE_CHANGED:
                case EMediaEvent.MEDIA_EVENT_CURSOR_CHANGED:
                case EMediaEvent.MEDIA_EVENT_NAVIGATE_BEGIN:
                case EMediaEvent.MEDIA_EVENT_NAVIGATE_COMPLETE:
                case EMediaEvent.MEDIA_EVENT_PROGRESS_UPDATED:
                case EMediaEvent.MEDIA_EVENT_STATUS_TEXT_CHANGED:
                case EMediaEvent.MEDIA_EVENT_LOCATION_CHANGED:
                case EMediaEvent.MEDIA_EVENT_NAVIGATE_ERROR_PAGE:
                case EMediaEvent.MEDIA_EVENT_CLICK_LINK_HREF:
                case EMediaEvent.MEDIA_EVENT_CLICK_LINK_NOFOLLOW:
                case EMediaEvent.MEDIA_EVENT_PLUGIN_FAILED:
                case EMediaEvent.MEDIA_EVENT_PLUGIN_FAILED_LAUNCH:
                case EMediaEvent.MEDIA_EVENT_NAME_CHANGED:
                case EMediaEvent.MEDIA_EVENT_CLOSE_REQUEST:
                case EMediaEvent.MEDIA_EVENT_PICK_FILE_REQUEST:
                case EMediaEvent.MEDIA_EVENT_FILE_DOWNLOAD:
                case EMediaEvent.MEDIA_EVENT_GEOMETRY_CHANGE:
                case EMediaEvent.MEDIA_EVENT_AUTH_REQUEST:
                case EMediaEvent.MEDIA_EVENT_LINK_HOVERED:
                    break;
            }
        }

        // ---- the notification callbacks ----

        private void callback_play_media(NotificationResponse response, LLParcel parcel)
        {
            int option = response.Option;
            if ((option == 0) || (option == 1))
            {
                if (option == 1)
                {
                    gSavedSettings.setBOOL("AudioStreamingVideo", true);
                }
                if (gSavedSettings.getBOOL("MediaEnableFilter"))
                {
                    filterMediaUrl(parcel);
                }
                else
                {
                    play(parcel);
                }
            }
            else // option == 2
            {
                gSavedSettings.setBOOL("AudioStreamingVideo", false);
            }
            gSavedSettings.setWarningBOOL("FirstStreamingVideo", false);
        }

        private void callback_enable_media_filter(NotificationResponse response, LLParcel parcel)
        {
            int option = response.Option;
            gSavedSettings.setWarningBOOL("FirstMediaFilter", false);
            if (option == 0)
            {
                filterMediaUrl(parcel);
            }
            else // option == 1
            {
                gSavedSettings.setBOOL("MediaEnableFilter", false);
                play(parcel);
            }
        }

        public void filterMediaUrl(LLParcel parcel)
        {
            // CF-DEVIATION: Firestorm always has an agent parcel to filter; without one there is nothing to do.
            if (parcel == null) return;
            EnsureListLoaded();

            // First use dialog
            if (gSavedSettings.getWarningBOOL("FirstMediaFilter", true))
            {
                AddNotification("EnableMediaFilter", JsonValue.Object(), null,
                    (n, r) => callback_enable_media_filter(r, parcel));
                return;
            }

            LLParcel currentparcel = getAgentParcel();

            MediaLog.Info("Media", "Current media: " + mCurrentMedia.getMediaURL());
            MediaLog.Info("Media", "New media: " + parcel.getMediaURL());

            // If there is no alert active, filter the media and flag media
            //  queue empty.
            if (!mMediaFilterAlertActive)
            {
                if (parcel.getMediaURL() == mCurrentMedia.getMediaURL() && !mMediaReFilter)
                {
                    MediaLog.Info("Media", "Media URL filter: no active alert, same URL as previous: " + parcel.getMediaURL());
                    mCurrentMedia = parcel.copy();
                    if (SameName(parcel, currentparcel) && mMediaLastActionPlay)
                    {
                        // Only play if we're still there.
                        play(parcel);
                    }
                    mMediaQueueEmpty = true;
                    return;
                }

                MediaLog.Info("Media", "Media URL filter: no active alert, filtering new URL: " + parcel.getMediaURL());
                mMediaQueueEmpty = true;
            }
            // If an alert is active, place the media in the media queue if not the same as previous request
            else
            {
                if (!mMediaQueueEmpty)
                {
                    if (parcel.getMediaURL() != mQueuedMedia.getMediaURL())
                    {
                        MediaLog.Info("Media", "Media URL filter: active alert, replacing current queued media URL with: " + mQueuedMedia.getMediaURL());
                        mQueuedMedia = parcel.copy();
                        mMediaQueueEmpty = false;
                    }
                    mMediaCommandQueue = 0;
                    return;
                }
                else
                {
                    if (parcel.getMediaURL() != mCurrentMedia.getMediaURL())
                    {
                        MediaLog.Info("Media", "Media URL filter: active alert, nothing queued, adding new queued media URL: " + mQueuedMedia.getMediaURL());
                        mQueuedMedia = parcel.copy();
                        mMediaQueueEmpty = false;
                    }
                    mMediaCommandQueue = 0;
                    return;
                }
            }

            string media_url = parcel.getMediaURL();
            if (media_url.Length == 0)
            {
                // Treat it as allowed; it'll get stopped elsewhere
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    // We haven't moved, so let it run.
                    play(parcel);
                }
                return;
            }

            if (media_url == mMediaLastURL)
            {
                // Don't bother the user if all we're doing is repeating
                //  ourselves.
                if (mMediaLastActionPlay)
                {
                    // We played it last time...so if we're still there...
                    mCurrentMedia = parcel.copy();
                    if (SameName(parcel, currentparcel))
                    {
                        // The parcel hasn't changed (we didn't
                        //  teleport, or move), so play it again, Sam.
                        play(parcel);
                    }
                }
                return;
            }

            mMediaLastURL = media_url;

            string media_action;
            string domain = extractDomain(media_url);

            media_action = MediaFilterDomainList.FindAction(media_url, domain);
            if (media_action == "allow")
            {
                MediaLog.Info("MediaFilter", "Media filter: URL allowed by whitelist: " + parcel.getMediaURL());
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    play(parcel);
                }
                mMediaLastActionPlay = true;
            }
            else if (media_action == "deny")
            {
                ReportToNearbyChat("MediaFilterMediaContentBlocked", JsonValue.Object().Set("DOMAIN", domain));
                mMediaLastActionPlay = false;
            }
            else
            {
                // We haven't been told what to do, and no alert is already
                //  active, so put up the alert and note the fact.
                JsonValue args = JsonValue.Object().Set("MEDIAURL", media_url).Set("MEDIADOMAIN", domain);
                mMediaFilterAlertActive = true;
                mCurrentAlertMedia = parcel.copy();
                LLParcel pParcel = mCurrentAlertMedia;
                if (gSavedSettings.getBOOL("MediaFilterSinglePrompt"))
                {
                    AddNotification("MediaAlertSingle", args, null, (n, r) => callback_media_alert_single(r, pParcel));
                }
                else
                {
                    AddNotification("MediaAlert", args, null, (n, r) => callback_media_alert(r, pParcel));
                }
            }

            // No need to refilter now.
            mMediaReFilter = false;
        }

        // parcel->getName() == currentparcel->getName() (CF-DEVIATION: false without an agent parcel, where Firestorm
        // would dereference null)
        private static bool SameName(LLParcel parcel, LLParcel currentparcel) =>
            currentparcel != null && parcel.getName() == currentparcel.getName();

        private void callback_media_alert(NotificationResponse response, LLParcel parcel)
        {
            int option = response.Option;

            JsonValue args = JsonValue.Object();
            bool allow;
            string media_url = parcel.getMediaURL();
            string domain = extractDomain(media_url);
            if (option == 0) // allow
            {
                args.Set("ACTION", TeleportStrings.Trans("MediaFilterActionAllow"));
                args.Set("CONDITION", TeleportStrings.Trans("MediaFilterConditionAlways"));
                args.Set("LCONDITION", TeleportStrings.Trans("MediaFilterConditionAlwaysLower"));
                allow = true;
            }
            else
            {
                args.Set("ACTION", TeleportStrings.Trans("MediaFilterActionDeny"));
                args.Set("CONDITION", TeleportStrings.Trans("MediaFilterConditionNever"));
                args.Set("LCONDITION", TeleportStrings.Trans("MediaFilterConditionNeverLower"));
                allow = false;
            }
            args.Set("MEDIAURL", media_url);
            args.Set("MEDIADOMAIN", domain);
            AddNotification("MediaAlert2", args, null, (n, r) => callback_media_alert2(r, parcel, allow));
        }

        private void callback_media_alert2(NotificationResponse response, LLParcel parcel, bool allow)
        {
            LLParcel currentparcel = getAgentParcel();

            int option = response.Option;
            string media_url = parcel.getMediaURL();
            string domain = extractDomain(media_url);

            mMediaLastActionPlay = false;
            if ((option == 0) && allow) //allow now
            {
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    play(parcel);
                }
                mMediaLastActionPlay = true;
            }
            else if ((option == 1) && allow) // Whitelist domain
            {
                MediaFilterDomainList.Append(domain, "allow", gSavedSettings.PerAccountDir);
                ReportToNearbyChat("MediaFilterMediaContentDomainAlwaysAllowed", JsonValue.Object().Set("DOMAIN", domain));
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    play(parcel);
                }
                mMediaLastActionPlay = true;
            }
            else if ((option == 1) && !allow) //Blacklist domain
            {
                MediaFilterDomainList.Append(domain, "deny", gSavedSettings.PerAccountDir);
                ReportToNearbyChat("MediaFilterMediaContentDomainAlwaysBlocked", JsonValue.Object().Set("DOMAIN", domain));
            }
            else if ((option == 2) && allow) // Whitelist URL
            {
                MediaFilterDomainList.Append(media_url, "allow", gSavedSettings.PerAccountDir);
                ReportToNearbyChat("MediaFilterMediaContentUrlAlwaysAllowed", JsonValue.Object().Set("MEDIAURL", media_url));
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    play(parcel);
                }
                mMediaLastActionPlay = true;
            }
            else if ((option == 2) && !allow) //Blacklist URL
            {
                MediaFilterDomainList.Append(media_url, "deny", gSavedSettings.PerAccountDir);
                ReportToNearbyChat("MediaFilterMediaContentUrlAlwaysBlocked", JsonValue.Object().Set("MEDIAURL", media_url));
            }

            // We've dealt with the alert, so mark it as inactive.
            mMediaFilterAlertActive = false;

            CheckQueues();
        }

        private void callback_media_alert_single(NotificationResponse response, LLParcel parcel)
        {
            LLParcel currentparcel = getAgentParcel();

            int option = response.Option;
            string media_url = parcel.getMediaURL();
            string domain = extractDomain(media_url);

            mMediaLastActionPlay = false;
            if (option == 0) //allow now
            {
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    play(parcel);
                }
                mMediaLastActionPlay = true;
            }
            else if (option == 2) //Blacklist domain
            {
                MediaFilterDomainList.Append(domain, "deny", gSavedSettings.PerAccountDir);
                ReportToNearbyChat("MediaFilterMediaContentDomainAlwaysBlocked", JsonValue.Object().Set("DOMAIN", domain));
            }
            else if (option == 3) // Whitelist domain
            {
                MediaFilterDomainList.Append(domain, "allow", gSavedSettings.PerAccountDir);
                ReportToNearbyChat("MediaFilterMediaContentDomainAlwaysAllowed", JsonValue.Object().Set("DOMAIN", domain));
                mCurrentMedia = parcel.copy();
                if (SameName(parcel, currentparcel))
                {
                    play(parcel);
                }
                mMediaLastActionPlay = true;
            }

            // We've dealt with the alert, so mark it as inactive.
            mMediaFilterAlertActive = false;

            CheckQueues();
        }

        // "Check for any queued alerts." (shared by callback_media_alert2 / callback_media_alert_single)
        private void CheckQueues()
        {
            // CF-DEVIATION: "if (!inst->mMusicQueueEmpty) filterAudioUrl(mQueuedMusic)" is the parcel music thread's
            // (its own queue, drained by its own alert callbacks).
            if (!mMediaQueueEmpty)
            {
                // There's a queued media stream. Ask about it.
                LLParcel pParcel = mQueuedMedia;
                filterMediaUrl(pParcel);
            }
            else if (mMediaCommandQueue != 0)
            {
                // There's a queued media command. Process it.
                if (mMediaCommandQueue == PARCEL_MEDIA_COMMAND_STOP)
                {
                    MediaLog.Info("Media", "Executing Queued PARCEL_MEDIA_STOP command.");
                    stop();
                }
                else if (mMediaCommandQueue == PARCEL_MEDIA_COMMAND_PAUSE)
                {
                    MediaLog.Info("Media", "Executing Queued PARCEL_MEDIA_PAUSE command.");
                    pause();
                }
                else if (mMediaCommandQueue == PARCEL_MEDIA_COMMAND_UNLOAD)
                {
                    MediaLog.Info("Media", "Executing Queued PARCEL_MEDIA_UNLOAD command.");
                    stop();
                }
                else if (mMediaCommandQueue == PARCEL_MEDIA_COMMAND_TIME)
                {
                    MediaLog.Info("Media", "Executing Queued PARCEL_MEDIA_TIME command.");
                    seek(mMediaCommandTime);
                }
                mMediaCommandQueue = 0;
            }
        }

        public void saveDomainFilterList()
        {
            MediaFilterDomainList.saveDomainFilterList(gSavedSettings.PerAccountDir);
        }

        public void loadDomainFilterList()
        {
            MediaFilterDomainList.loadDomainFilterList(gSavedSettings.PerAccountDir);
        }

        public string extractDomain(string url) => MediaFilterDomainList.extractDomain(url);

        // ---- helpers the ported code calls ----

        /// <summary>
        /// LLNotifications::instance().add(name, args, payload, functor). ClientNotifications is the teleport worker's,
        /// so the window is added there; the answer runs on the media thread. onAdded gets the window's id (or null)
        /// on the media thread.
        /// </summary>
        internal static void AddNotification(string name, JsonValue args, JsonValue payload,
            Action<JsonValue, NotificationResponse> functor, Action<string> onAdded = null)
        {
            TeleportService.Post(() =>
            {
                string id = ClientNotifications.Add(name, args ?? JsonValue.Object(), payload,
                    functor == null ? (Action<JsonValue, NotificationResponse>)null
                        : (p, r) => MediaService.Post(() => functor(p, r)));
                if (onAdded != null) MediaService.Post(() => onAdded(id));
            });
        }

        /// <summary>FSCommon::report_to_nearby_chat(LLTrans::getString(key, args)).</summary>
        internal static void ReportToNearbyChat(string key, JsonValue args)
        {
            TeleportService.Op("report_nearby_chat", JsonValue.Object().Set("key", key).Set("args", args ?? JsonValue.Object()));
        }
    }

    // TODO: observer
    /*
    void LLViewerParcelMediaNavigationObserver::onNavigateComplete( const EventType& event_in )
    ...
    */

    /// <summary>newview/llviewerparcelmediaautoplay.cpp: an LLEventTimer(1) that autoplays the agent parcel's media.</summary>
    public sealed class LLViewerParcelMediaAutoPlay
    {
        private const float AUTOPLAY_TIME = 5;          // how many seconds before we autoplay
        private const float AUTOPLAY_SIZE = 24 * 24;    // how big the texture must be (pixel area) before we autoplay
        private const float AUTOPLAY_SPEED = 0.1f;      // how slow should the agent be moving to autoplay

        private static LLViewerParcelMediaAutoPlay sInstance;
        public static LLViewerParcelMediaAutoPlay getInstance() => sInstance ?? (sInstance = new LLViewerParcelMediaAutoPlay());
        internal static void ResetInstance() => sInstance = null;

        private static MediaSettings gSavedSettings => MediaService.gSavedSettings;

        private readonly float mPeriod = 1;
        private double mNextTick;

        private int mLastParcelID;
        private string mLastRegionID = "";
        private bool mPlayed;
        private float mTimeInParcel;

        private LLViewerParcelMediaAutoPlay()
        {
            mLastParcelID = -1;
            mPlayed = false;
            mTimeInParcel = 0;
            mNextTick = LLMediaDataClient.Now() + mPeriod;
        }

        // static
        public static void playStarted()
        {
            getInstance().mPlayed = true;
        }

        /// <summary>LLEventTimer: tick() once a period (media thread, from MediaService's tick).</summary>
        internal static void TickTimer()
        {
            if (sInstance == null) return;     // made with LLViewerParcelMedia, as in Firestorm
            double now = LLMediaDataClient.Now();
            if (now < sInstance.mNextTick) return;
            sInstance.mNextTick = now + sInstance.mPeriod;
            sInstance.tick();
        }

        public bool tick()
        {
            LLParcel this_parcel = null;
            string this_media_url = "";
            string this_media_type = "";
            LLUUID this_media_texture_id = LLUUID.Null;
            int this_parcel_id = 0;
            string this_region_id = "";

            bool this_region = LLViewerParcelMedia.HasAgentRegion();

            if (this_region)
            {
                this_region_id = LLViewerParcelMedia.RegionKey();
            }

            this_parcel = LLViewerParcelMedia.getAgentParcel();

            if (this_parcel != null)
            {
                this_media_url = this_parcel.getMediaURL();

                this_media_type = this_parcel.getMediaType();

                this_media_texture_id = this_parcel.getMediaID();

                this_parcel_id = this_parcel.getLocalID();
            }

            if (this_parcel_id != mLastParcelID ||
                this_region_id != mLastRegionID)
            {
                // we've entered a new parcel
                mPlayed = false;                    // we haven't autoplayed yet
                mTimeInParcel = 0;                  // reset our timer
                mLastParcelID = this_parcel_id;
                mLastRegionID = this_region_id;
            }

            mTimeInParcel += mPeriod;               // increase mTimeInParcel by the amount of time between ticks

            if ((!mPlayed) &&                           // if we've never played
                (mTimeInParcel > AUTOPLAY_TIME) &&      // and if we've been here for so many seconds
                (this_media_url.Length != 0) &&         // and if the parcel has media
                (!string.Equals(this_media_type, LLMIMETypes.getDefaultMimeType(), StringComparison.OrdinalIgnoreCase)) &&
                (!LLViewerParcelMedia.getInstance().hasParcelMedia()))    // and if the media is not already playing
            {
                if (this_media_texture_id.notNull())    // and if the media texture is good
                {
                    // CF-PORT-NEXT(MEDIA): LLViewerTextureManager::getMediaTexture(id)->getMaxVirtualSize() and
                    // gAgent.getVelocity() are not in the media snapshot; both tests pass until the library adds them.
                    float image_size = AUTOPLAY_SIZE + 1;
                    float agent_speed = 0;

                    if (agent_speed < AUTOPLAY_SPEED) // and if the agent is stopped (slow enough)
                    {
                        if (image_size > AUTOPLAY_SIZE)    // and if the target texture is big enough on screen
                        {
                            if (this_parcel != null)
                            {
                                int autoplay_mode = gSavedSettings.getS32("ParcelMediaAutoPlayEnable");

                                switch (autoplay_mode)
                                {
                                    case 0:
                                        // Disabled
                                        break;
                                    case 1:
                                        // Play, default value for ParcelMediaAutoPlayEnable
                                        if (gSavedSettings.getBOOL("MediaEnableFilter"))
                                        {
                                            LLViewerParcelMedia.getInstance().filterMediaUrl(this_parcel);
                                        }
                                        else
                                        {
                                            LLViewerParcelMedia.getInstance().play(this_parcel);
                                        }
                                        break;
                                    case 2:
                                    default:
                                    {
                                        // Ask
                                        LLViewerParcelAskPlay.getInstance().askToPlay(this_region_id,
                                                                                      this_parcel.getLocalID(),
                                                                                      this_parcel.getMediaURL(),
                                                                                      onStartMediaResponse);
                                        break;
                                    }
                                }
                            }

                            mPlayed = true;
                        }
                    }
                }
            }

            return false; // continue ticking forever please.
        }

        //static
        public static void onStartMediaResponse(string region_id, int parcel_id, string url, bool play)
        {
            if (play)
            {
                LLParcel parcel = LLViewerParcelMedia.getAgentParcel();

                // make sure we are still there
                if (parcel != null && parcel.getLocalID() == parcel_id && LLViewerParcelMedia.RegionKey() == region_id)
                {
                    LLViewerParcelMedia.getInstance().play(parcel);
                }
            }
        }
    }

    /// <summary>newview/llviewerparcelaskplay.cpp (the ParcelPlayingMedia prompt and media_autoplay.xml).</summary>
    public sealed class LLViewerParcelAskPlay
    {
        // functor expects functor(region_id, parcel_id, url, play/stop)
        public delegate void ask_callback(string region_id, int parcel_id, string url, bool play);

        private enum EAskPlayMode
        {
            ASK_PLAY_IGNORE = 0,
            ASK_PLAY_PLAY,
            ASK_PLAY_ASK
        }

        private sealed class ParcelData
        {
            public DateTime mDate;
            public EAskPlayMode mMode;
        }

        private static LLViewerParcelAskPlay sInstance;
        public static LLViewerParcelAskPlay getInstance() => sInstance ?? (sInstance = new LLViewerParcelAskPlay());
        public static bool instanceExists() => sInstance != null;

        private static MediaSettings gSavedSettings => MediaService.gSavedSettings;

        // CF-DEVIATION: keyed by the region key (LLViewerParcelMedia.RegionKey: the region id when the snapshot has
        // it, else its handle) rather than the region's LLUUID.
        private readonly Dictionary<string, Dictionary<int, ParcelData>> mRegionMap =
            new Dictionary<string, Dictionary<int, ParcelData>>();

        // only one notification is supposed to exists and be visible
        // (the window's id; mNotificationSerial tells a cancel apart from a window still being added)
        private string pNotification;
        private long mNotificationSerial;
        private bool mLoaded;

        private LLViewerParcelAskPlay()
        {
        }

        // cleanupSingleton() + LLAppViewer::cleanup's saveSettings(). CF-DEVIATION: when the media thread stops or a
        // new session starts.
        internal static void ResetInstance()
        {
            if (sInstance != null)
            {
                sInstance.cancelNotification();
                if (sInstance.mLoaded) sInstance.saveSettings();
            }
            sInstance = null;
        }

        // llstartup.cpp's loadSettings() at login. CF-DEVIATION: on first use, once the settings folder is known.
        private void EnsureLoaded()
        {
            if (mLoaded || gSavedSettings.PerAccountDir.Length == 0) return;
            mLoaded = true;
            loadSettings();
        }

        public void askToPlay(string region_id, int parcel_id, string url, ask_callback cb)
        {
            EnsureLoaded();
            EAskPlayMode mode = getPlayMode(region_id, parcel_id);

            switch (mode)
            {
                case EAskPlayMode.ASK_PLAY_IGNORE:
                    cb(region_id, parcel_id, url, false);
                    break;
                case EAskPlayMode.ASK_PLAY_PLAY:
                    cb(region_id, parcel_id, url, true);
                    break;
                case EAskPlayMode.ASK_PLAY_ASK:
                default:
                {
                    // create or re-create notification
                    // Note: will create and immediately cancel one notification if region has both media and music
                    // since ask play does not distinguish media from music and media can be used as music
                    cancelNotification();

                    // if (LLStartUp::getStartupState() > STATE_PRECACHE): CF-DEVIATION: parcel media only exists in
                    // world here, past STATE_PRECACHE, so the startup workaround (just play) never applies.
                    {
                        JsonValue args = JsonValue.Object().Set("URL", url);
                        JsonValue payload = JsonValue.Object()
                            .Set("url", url) // or we can extract it from notification["substitutions"]
                            .Set("parcel_id", parcel_id)
                            .Set("region_id", region_id);
                        long serial = ++mNotificationSerial;
                        LLViewerParcelMedia.AddNotification("ParcelPlayingMedia", args, payload,
                            (p, r) => onAskPlayResponse(p, r, cb),
                            id =>
                            {
                                if (sInstance != this || serial != mNotificationSerial)
                                {
                                    // cancelled while it was being added
                                    if (id != null) TeleportService.Post(() => ClientNotifications.Close(id));
                                    return;
                                }
                                pNotification = id;
                            });
                    }
                }
                break;
            }
        }

        public void cancelNotification()
        {
            ++mNotificationSerial;
            if (pNotification != null)
            {
                // Force a responce
                // Alternative is to mark notification as unique
                string id = pNotification;
                TeleportService.Post(() => ClientNotifications.Close(id));
                pNotification = null;
            }
        }

        public void resetCurrentParcelSetting()
        {
            LLParcel agent_parcel = LLViewerParcelMedia.getAgentParcel();
            if (agent_parcel != null && LLViewerParcelMedia.HasAgentRegion())
            {
                resetSetting(LLViewerParcelMedia.RegionKey(), agent_parcel.getLocalID());
            }
        }

        public void resetSetting(string region_id, int parcel_id)
        {
            if (mRegionMap.TryGetValue(region_id, out Dictionary<int, ParcelData> found))
            {
                found.Remove(parcel_id);
            }
        }

        public static void resetSettings()
        {
            if (instanceExists())
            {
                getInstance().mRegionMap.Clear();
            }
            try
            {
                string path = getAskPlayFilename();
                if (path.Length != 0) File.Delete(path);
            }
            catch (Exception) { }
        }

        private void setSetting(string region_id, int parcel_id, ParcelData data)
        {
            if (!mRegionMap.TryGetValue(region_id, out Dictionary<int, ParcelData> map))
            {
                map = new Dictionary<int, ParcelData>();
                mRegionMap[region_id] = map;
            }
            map[parcel_id] = data;
        }

        private ParcelData getSetting(string region_id, int parcel_id)
        {
            if (mRegionMap.TryGetValue(region_id, out Dictionary<int, ParcelData> found))
            {
                if (found.TryGetValue(parcel_id, out ParcelData found_parcel))
                {
                    return found_parcel;
                }
            }
            return null;
        }

        private EAskPlayMode getPlayMode(string region_id, int parcel_id)
        {
            EAskPlayMode mode = EAskPlayMode.ASK_PLAY_ASK;
            ParcelData data = getSetting(region_id, parcel_id);
            if (data != null)
            {
                mode = data.mMode;
                // refresh date
                data.mDate = DateTime.UtcNow;
            }
            return mode;
        }

        private void setPlayMode(string region_id, int parcel_id, EAskPlayMode mode)
        {
            ParcelData data = new ParcelData();
            data.mMode = mode;
            data.mDate = DateTime.UtcNow;
            setSetting(region_id, parcel_id, data);
        }

        //static
        private static void onAskPlayResponse(JsonValue payload, NotificationResponse response, ask_callback cb)
        {
            int option = response.Option;

            string region_id = payload["region_id"].AsString() ?? "";
            int parcel_id = payload["parcel_id"].AsInt();
            string url = payload["url"].AsString() ?? "";

            bool play = option == 1;

            cb(region_id, parcel_id, url, play);

            LLViewerParcelAskPlay inst = getInstance();
            inst.pNotification = null;
            // CF-PORT-NEXT(UI): ClientNotifications has no <ignore> check box yet, so isIgnored() ("Always choose this
            // option for this land") is always false and no choice is saved.
            bool save_choice = false; // checkbox selected
            if (save_choice)
            {
                EAskPlayMode mode = (play) ? EAskPlayMode.ASK_PLAY_PLAY : EAskPlayMode.ASK_PLAY_IGNORE;
                inst.setPlayMode(region_id, parcel_id, mode);
            }
        }

        // static
        private static string getAskPlayFilename()
        {
            string dir = gSavedSettings.PerAccountDir;
            return dir.Length != 0 ? Path.Combine(dir, "media_autoplay.xml") : "";
        }

        public void loadSettings()
        {
            mRegionMap.Clear();

            string path = getAskPlayFilename();
            if (path.Length == 0 || !File.Exists(path))
            {
                return;
            }

            JsonValue autoplay_llsd;
            try
            {
                autoplay_llsd = LLSDText.Deserialize(File.ReadAllText(path));
            }
            catch (Exception)
            {
                return;
            }

            if (autoplay_llsd == null || !autoplay_llsd.IsObject)
            {
                return;
            }

            foreach (KeyValuePair<string, JsonValue> iter_region in autoplay_llsd.Members)
            {
                string region_id = iter_region.Key;
                mRegionMap[region_id] = new Dictionary<int, ParcelData>();

                JsonValue parcel_map = iter_region.Value;

                if (parcel_map.IsObject)
                {
                    foreach (KeyValuePair<string, JsonValue> iter_parcel in parcel_map.Members)
                    {
                        if (!iter_parcel.Value.IsObject)
                        {
                            break;
                        }
                        if (!int.TryParse(iter_parcel.Key, NumberStyles.Integer, CultureInfo.InvariantCulture, out int parcel_id))
                        {
                            break;
                        }
                        ParcelData data = new ParcelData();
                        data.mMode = (EAskPlayMode)iter_parcel.Value["mode"].AsInt();
                        DateTime.TryParse(iter_parcel.Value["date"].AsString() ?? "", CultureInfo.InvariantCulture,
                            DateTimeStyles.AdjustToUniversal | DateTimeStyles.AssumeUniversal, out data.mDate);
                        mRegionMap[region_id][parcel_id] = data;
                    }
                }
            }
        }

        public void saveSettings()
        {
            string path = getAskPlayFilename();
            if (path.Length == 0) return;

            var sb = new StringBuilder();
            sb.Append("<?xml version=\"1.0\" ?>\n<llsd>\n<map>\n");
            foreach (KeyValuePair<string, Dictionary<int, ParcelData>> iter_region in mRegionMap)
            {
                if (iter_region.Value.Count == 0)
                {
                    continue;
                }
                sb.Append("  <key>").Append(SecurityElement.Escape(iter_region.Key)).Append("</key>\n  <map>\n");

                foreach (KeyValuePair<int, ParcelData> iter_parcel in iter_region.Value)
                {
                    if (iter_parcel.Value.mDate.AddDays(30) > DateTime.UtcNow)
                    {
                        // write unexpired parcels
                        sb.Append("    <key>").Append(iter_parcel.Key.ToString(CultureInfo.InvariantCulture)).Append("</key>\n");
                        sb.Append("    <map>\n      <key>mode</key>\n      <integer>")
                          .Append(((int)iter_parcel.Value.mMode).ToString(CultureInfo.InvariantCulture))
                          .Append("</integer>\n      <key>date</key>\n      <date>")
                          .Append(iter_parcel.Value.mDate.ToString("yyyy-MM-ddTHH:mm:ss.ffZ", CultureInfo.InvariantCulture))
                          .Append("</date>\n    </map>\n");
                    }
                }
                sb.Append("  </map>\n");
            }
            sb.Append("</map>\n</llsd>\n");

            try
            {
                File.WriteAllText(path, sb.ToString());
            }
            catch (Exception e)
            {
                MediaLog.Warn("Media", "Couldn't save " + path + ": " + e.Message);
            }
        }
    }
}
