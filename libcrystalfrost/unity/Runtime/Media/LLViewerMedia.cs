// libcrystalfrost - newview/llviewermedia.{h,cpp} (LLViewerMedia, LLViewerMediaImpl, LLViewerMediaEventEmitter) in C#.
// Runs on the media thread (MediaService); the Unity main thread never calls in directly (MediaService.Post).
//
// CF-DEVIATION (whole file):
//  - LLPluginClassMedia is MediaPluginProxy (IMediaPlugin): commands queue to the Unity-side IMediaPluginHost, state
//    and events come back from it (see MediaPlugin.cs). LLPluginProcessParent's read thread does not exist.
//  - LLViewerMediaTexture / GL uploads (preMediaTexUpdate, doMediaTexUpdate, updateMediaImage) are the host's job: the
//    plugin renders straight into the texture named by the impl's texture id. Face binding and the texture's
//    "playing" state go to IFaceMediaSink.
//  - LLVOVolume is MediaObject (the media half; the object itself lives in the library).
//  - UI (LLNotifications, LLViewerMediaFocus, LLURLDispatcher, LLFloaterWebContent, file pickers) is reached through
//    the C# events on LLViewerMedia; nothing here waits on an answer.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Manip;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>LLViewerMediaObserver (llviewermediaobserver.h).</summary>
    public interface ILLViewerMediaObserver
    {
        void handleMediaEvent(IMediaPlugin self, EMediaEvent ev);
    }

    /// <summary>
    /// LLViewerMediaFocus, the part the media core reads.
    /// CF-PORT-NEXT(MEDIA): LLViewerMediaFocus itself (focus on click, zoom, the prim media controls) is UI; the media
    /// UI sets the focused object/face here through MediaService.Post.
    /// </summary>
    public static class LLViewerMediaFocus
    {
        private static LLUUID sFocusedObjectID = LLUUID.Null;
        public static LLUUID getFocusedObjectID() => sFocusedObjectID;
        public static void setFocusedObjectID(LLUUID id) => sFocusedObjectID = id;
    }

    /// <summary>LLViewerMediaEventEmitter: observer fan-out.</summary>
    public class LLViewerMediaEventEmitter
    {
        private readonly List<ILLViewerMediaObserver> mObservers = new List<ILLViewerMediaObserver>();

        public bool addObserver(ILLViewerMediaObserver observer)
        {
            if (observer == null) return false;
            if (mObservers.Contains(observer)) return false;
            mObservers.Add(observer);
            return true;
        }

        public bool remObserver(ILLViewerMediaObserver observer)
        {
            if (observer == null) return false;
            return mObservers.Remove(observer);
        }

        public virtual void emitEvent(IMediaPlugin media, EMediaEvent ev)
        {
            // Broadcast the event to any observers.
            foreach (ILLViewerMediaObserver o in mObservers.ToArray())
            {
                o.handleMediaEvent(media, ev);
            }
        }
    }

    public sealed class LLViewerMedia
    {
        public const string AUTO_PLAY_MEDIA_SETTING = "ParcelMediaAutoPlayEnable";
        public const string SHOW_MEDIA_ON_OTHERS_SETTING = "MediaShowOnOthers";
        public const string SHOW_MEDIA_WITHIN_PARCEL_SETTING = "MediaShowWithinParcel";
        public const string SHOW_MEDIA_OUTSIDE_PARCEL_SETTING = "MediaShowOutsideParcel";

        private const int MAX_MEDIA_INSTANCES_DEFAULT = 8;
        private const int MEDIA_INSTANCES_MIN_LIMIT = 6; // 4 'permanent' floaters plus reserve for dynamic ones

        // ---- the file statics ----
        internal static readonly List<LLViewerMediaImpl> sViewerMediaImplList = new List<LLViewerMediaImpl>();
        internal static readonly Dictionary<LLUUID, LLViewerMediaImpl> sViewerMediaTextureIDMap = new Dictionary<LLUUID, LLViewerMediaImpl>();
        internal static double sMediaCreateTimerExpiry; // LLTimer sMediaCreateTimer (expiry time; 0 = expired)
        internal const float LLVIEWERMEDIA_CREATE_DELAY = 1.0f;
        private static float sGlobalVolume = 1.0f;
        private static bool sForceUpdate;
        private static LLUUID sOnlyAudibleTextureID = LLUUID.Null;
        private static double sLowestLoadableImplInterest;

        private static LLViewerMedia sInstance;

        private bool mAnyMediaShowing;
        private bool mAnyMediaPlaying;
        private int mMaxIntances = MAX_MEDIA_INSTANCES_DEFAULT;
        private int mLastPluginInstancesTotal = int.MinValue;

        // ---- UI hooks (raised on the media thread; handlers must not block) ----

        /// <summary>LLNotificationsUtil::add(name, args) (NoPlugin, MediaPluginFailed, MediaFileDownloadUnsupported...).</summary>
        public static event Action<string, JsonValue> NotificationRequested;
        /// <summary>
        /// MEDIA_EVENT_AUTH_REQUEST: show "AuthRequest" with HOST_NAME/REALM for this media id; answer with
        /// LLViewerMedia.onAuthSubmit (through MediaService.Post).
        /// </summary>
        public static event Action<LLUUID, string, string> AuthRequested;
        /// <summary>MEDIA_EVENT_PICK_FILE_REQUEST: (media id, multiple). Answer with LLViewerMediaImpl.sendPickFileResponse.</summary>
        public static event Action<LLUUID, bool> PickFileRequested;
        /// <summary>LLURLDispatcher::dispatch(url, nav_type, NULL, trusted) for MEDIA_EVENT_CLICK_LINK_NOFOLLOW.</summary>
        public static event Action<string, string, bool> UrlDispatchRequested;
        /// <summary>LLFloaterWebContent::closeRequest(uuid).</summary>
        public static event Action<string> WebContentCloseRequested;
        /// <summary>LLFloaterWebContent::geometryChanged(uuid, x, y, width, height).</summary>
        public static event Action<string, int, int, int, int> WebContentGeometryChanged;
        /// <summary>Every event LLViewerMediaImpl::emitEvent passes on (the observers' view).</summary>
        public static event Action<LLViewerMediaImpl, EMediaEvent> MediaEventEmitted;

        internal static void RaiseNotification(string name, JsonValue args)
        {
            try { NotificationRequested?.Invoke(name, args ?? JsonValue.Object()); }
            catch (Exception e) { MediaLog.Warn("Media", "NotificationRequested handler threw: " + e); }
        }

        internal static void Raise(Action a)
        {
            try { a(); }
            catch (Exception e) { MediaLog.Warn("Media", "Media UI hook threw: " + e); }
        }

        internal static void RaiseAuth(LLUUID id, string host, string realm) => Raise(() => AuthRequested?.Invoke(id, host, realm));
        internal static void RaisePickFile(LLUUID id, bool multiple) => Raise(() => PickFileRequested?.Invoke(id, multiple));
        internal static void RaiseUrlDispatch(string url, string nav, bool trusted) => Raise(() => UrlDispatchRequested?.Invoke(url, nav, trusted));
        internal static void RaiseClose(string uuid) => Raise(() => WebContentCloseRequested?.Invoke(uuid));
        internal static void RaiseGeometry(string uuid, int x, int y, int w, int h) => Raise(() => WebContentGeometryChanged?.Invoke(uuid, x, y, w, h));
        internal static void RaiseEmitted(LLViewerMediaImpl impl, EMediaEvent ev) => Raise(() => MediaEventEmitted?.Invoke(impl, ev));

        /// <summary>
        /// LLMuteList::isMuted(id) for the mute check in calculateInterest.
        /// CF-PORT-NEXT(MEDIA): the mute list lives in the library; until it is bridged nothing is muted.
        /// </summary>
        public static Func<LLUUID, bool> IsMuted = null;

        private static MediaSettings gSavedSettings => MediaService.gSavedSettings;
        internal static double Now() => LLMediaDataClient.Now();

        public static LLViewerMedia getInstance() => sInstance ?? (sInstance = new LLViewerMedia());

        internal static void ResetInstance()
        {
            sInstance = null;
            sViewerMediaImplList.Clear();
            sViewerMediaTextureIDMap.Clear();
            sGlobalVolume = 1.0f;
            sForceUpdate = false;
            sOnlyAudibleTextureID = LLUUID.Null;
            sLowestLoadableImplInterest = 0.0;
            sMediaCreateTimerExpiry = 0.0;
            LLViewerMediaImpl.sMimeTypesFailed.Clear();
        }

        // static
        public void initSingleton()
        {
            // gIdleCallbacks.addFunction(LLViewerMedia::onIdle) -> MediaService's tick calls onIdle.
            // CF-PORT-NEXT(MEDIA): setTeleportFinishedCallback -> MediaService.OnTeleportFinished must be called by the
            // client's teleport-finished handling.
            setMaxInstances(gSavedSettings.getS32("PluginInstancesTotal"));
            mLastPluginInstancesTotal = gSavedSettings.getS32("PluginInstancesTotal");
        }

        /// <summary>~LLViewerMedia plus the impls' teardown (the media thread is stopping).</summary>
        internal void shutdown()
        {
            foreach (LLViewerMediaImpl impl in sViewerMediaImplList.ToArray())
            {
                impl.destroyMediaSource();
            }
        }

        /// <summary>Physical memory in GB (SystemInfo.systemMemorySize / 1024 from the client; 0 = unknown).</summary>
        public static volatile float PhysicalMemoryGB;

        public void setMaxInstances(int max_instances)
        {
            // CF-DEVIATION: LLMemory::getMaxMemKB is not available to the runtime (.NET Standard 2.1, no engine
            // references); the client sets PhysicalMemoryGB (0 = unknown, treated as enough).
            const double MIN_PHYSICAL_MEMORY_GB = 8.0;
            double physical_mem_gb = PhysicalMemoryGB;
            if (physical_mem_gb > 0.0 && MIN_PHYSICAL_MEMORY_GB > physical_mem_gb)
            {
                mMaxIntances = Math.Max(max_instances - 2, MEDIA_INSTANCES_MIN_LIMIT);
            }
            else
            {
                mMaxIntances = Math.Max(max_instances, MEDIA_INSTANCES_MIN_LIMIT);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public LLViewerMediaImpl newMediaImpl(LLUUID texture_id, int media_width = 0, int media_height = 0,
                                              bool media_auto_scale = false, bool media_loop = false)
        {
            LLViewerMediaImpl media_impl = getMediaImplFromTextureID(texture_id);
            if (media_impl == null || texture_id.isNull())
            {
                // Create the media impl
                media_impl = new LLViewerMediaImpl(texture_id, media_width, media_height, media_auto_scale, media_loop);
            }
            else
            {
                media_impl.unload();
                media_impl.setTextureID(texture_id);
                media_impl.mMediaWidth = media_width;
                media_impl.mMediaHeight = media_height;
                media_impl.mMediaAutoScale = media_auto_scale;
                media_impl.mMediaLoop = media_loop;
            }

            return media_impl;
        }

        public LLViewerMediaImpl updateMediaImpl(LLMediaEntry media_entry, string previous_url, bool update_from_self)
        {
            // Try to find media with the same media ID
            LLViewerMediaImpl media_impl = getMediaImplFromTextureID(media_entry.MediaID);

            bool was_loaded = false;
            bool needs_navigate = false;

            if (media_impl != null)
            {
                was_loaded = media_impl.hasMedia();

                media_impl.setHomeURL(media_entry.HomeURL);

                media_impl.mMediaAutoScale = media_entry.AutoScale;
                media_impl.mMediaLoop = media_entry.AutoLoop;
                media_impl.mMediaWidth = media_entry.WidthPixels;
                media_impl.mMediaHeight = media_entry.HeightPixels;
                media_impl.mMediaAutoPlay = media_entry.AutoPlay;
                media_impl.mMediaEntryURL = media_entry.CurrentURL;
                if (media_impl.mMediaSource != null)
                {
                    media_impl.mMediaSource.setAutoScale(media_impl.mMediaAutoScale);
                    media_impl.mMediaSource.setLoop(media_impl.mMediaLoop);
                    media_impl.mMediaSource.setSize(media_entry.WidthPixels, media_entry.HeightPixels);
                }

                bool url_changed = (media_impl.mMediaEntryURL != previous_url);
                if (string.IsNullOrEmpty(media_impl.mMediaEntryURL))
                {
                    if (url_changed)
                    {
                        // The current media URL is now empty.  Unload the media source.
                        media_impl.unload();

                        MediaLog.Info("Media", "Unloading media instance (new current URL is empty).");
                    }
                }
                else
                {
                    // The current media URL is not empty.
                    // If (the media was already loaded OR the media was set to autoplay) AND this update didn't come from this agent,
                    // do a navigate.
                    bool auto_play = media_impl.isAutoPlayable();
                    if ((was_loaded || auto_play) && !update_from_self)
                    {
                        needs_navigate = url_changed;
                    }
                }
            }
            else
            {
                media_impl = newMediaImpl(
                    media_entry.MediaID,
                    media_entry.WidthPixels,
                    media_entry.HeightPixels,
                    media_entry.AutoScale,
                    media_entry.AutoLoop);

                media_impl.setHomeURL(media_entry.HomeURL);
                media_impl.mMediaAutoPlay = media_entry.AutoPlay;
                media_impl.mMediaEntryURL = media_entry.CurrentURL;
                if (media_impl.isAutoPlayable())
                {
                    needs_navigate = true;
                }
            }

            if (media_impl != null)
            {
                if (needs_navigate)
                {
                    media_impl.navigateTo(media_impl.mMediaEntryURL, "", true, true);
                    MediaLog.Info("Media", "navigating to URL " + media_impl.mMediaEntryURL);
                }
                else if (!string.IsNullOrEmpty(media_impl.mMediaURL) && (media_impl.mMediaURL != media_impl.mMediaEntryURL))
                {
                    // If we already have a non-empty media URL set and we aren't doing a navigate, update the media URL to match the media entry.
                    media_impl.mMediaURL = media_impl.mMediaEntryURL;

                    // If this causes a navigate at some point (such as after a reload), it should be considered server-driven so it isn't broadcast.
                    media_impl.mNavigateServerRequest = true;

                    MediaLog.Info("Media", "updating URL in the media impl to " + media_impl.mMediaEntryURL);
                }
            }

            return media_impl;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public static LLViewerMediaImpl getMediaImplFromTextureID(LLUUID texture_id)
        {
            LLViewerMediaImpl result = null;

            // Look up the texture ID in the texture id->impl map.
            if (sViewerMediaTextureIDMap.TryGetValue(texture_id, out LLViewerMediaImpl impl))
            {
                result = impl;
            }

            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        // CF-PORT-NEXT(MEDIA): LLVersionInfo's channel and version; the client sets these before Start.
        public static string ViewerChannel = "Killer Frost";
        public static string ViewerVersion = "0.0.0.0";

        public string getCurrentUserAgent()
        {
            // Don't use user-visible string to avoid
            // punctuation and strange characters.
            string skin_name = gSavedSettings.getString("SkinCurrent");

            // Just in case we need to check browser differences in A/B test
            // builds.
            string channel = ViewerChannel;

            // append our magic version number string to the browser user agent id
            // See the HTTP 1.0 and 1.1 specifications for allowed formats:
            // http://www.ietf.org/rfc/rfc1945.txt section 10.15
            // http://www.ietf.org/rfc/rfc2068.txt section 3.8
            // This was also helpful:
            // http://www.mozilla.org/build/revised-user-agent-strings.html
            return "SecondLife/" + ViewerVersion + " (" + channel + "; " + skin_name + " skin)";
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void updateBrowserUserAgent()
        {
            string user_agent = getCurrentUserAgent();

            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.mMediaSource != null && pimpl.mMediaSource.pluginSupportsMediaBrowser())
                {
                    pimpl.mMediaSource.setBrowserUserAgent(user_agent);
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool handleSkinCurrentChanged()
        {
            // gSavedSettings is already updated when this function is called.
            updateBrowserUserAgent();
            return true;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool textureHasMedia(LLUUID texture_id)
        {
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.getMediaTextureID() == texture_id)
                {
                    return true;
                }
            }
            return false;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setVolume(float volume)
        {
            if (volume != sGlobalVolume || sForceUpdate)
            {
                sGlobalVolume = volume;
                foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
                {
                    pimpl.updateVolume();
                }

                sForceUpdate = false;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public float getVolume() => sGlobalVolume;

        //////////////////////////////////////////////////////////////////////////////////////////
        public void muteListChanged()
        {
            // When the mute list changes, we need to check mute status on all impls.
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                pimpl.mNeedsMuteCheck = true;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool isInterestingEnough(MediaObject @object, double object_interest)
        {
            bool result = false;

            if (null == @object)
            {
                result = false;
            }
            // Focused?  Then it is interesting!
            else if (LLViewerMediaFocus.getFocusedObjectID() == @object.getID())
            {
                result = true;
            }
            // Selected?  Then it is interesting!
            else if (@object.isSelected())
            {
                result = true;
            }
            else
            {
                if (object_interest >= sLowestLoadableImplInterest)
                    result = true;
            }

            return result;
        }

        public static List<LLViewerMediaImpl> getPriorityList() => sViewerMediaImplList;

        // static
        // This is the predicate function used to sort sViewerMediaImplList by priority.
        public static bool priorityComparitor(LLViewerMediaImpl i1, LLViewerMediaImpl i2)
        {
            // isForcedUnloaded can be pricey, avoid a repeat,
            // note that this one is specifically i2, when everything else is i1
            // Consider making isForcedUnloaded cache the value temporarily?
            bool i2_forced_unloaded = i2.isForcedUnloaded();
            if (i1.isForcedUnloaded() != i2_forced_unloaded)
            {
                // Muted or failed items always go to the end of the list, period.
                return i2_forced_unloaded;
            }
            else if (i1.hasFocus() != i2.hasFocus())
            {
                // The item with user focus always comes to the front of the list, period.
                return i1.hasFocus();
            }
            else if (i1.isParcelMedia() != i2.isParcelMedia())
            {
                // The parcel media impl sorts above all other inworld media, unless one has focus.
                return i1.isParcelMedia();
            }
            else if (i1.getUsedInUI() != i2.getUsedInUI())
            {
                // UI elements sort above inworld media.
                return i1.getUsedInUI();
            }
            else if (i1.isPlayable() != i2.isPlayable())
            {
                // Playable items sort above ones that wouldn't play even if they got high enough priority
                return i1.isPlayable();
            }
            else if (i1.getInterest() == i2.getInterest())
            {
                // Generally this will mean both objects have zero interest.  In this case, sort on distance.
                return (i1.getProximityDistance() < i2.getProximityDistance());
            }
            else
            {
                // The object with the larger interest value should be earlier in the list, so we reverse the sense of the comparison here.
                return (i1.getInterest() > i2.getInterest());
            }
        }

        private static bool proximity_comparitor(LLViewerMediaImpl i1, LLViewerMediaImpl i2)
        {
            if (i1.getProximityDistance() < i2.getProximityDistance())
            {
                return true;
            }
            else if (i1.getProximityDistance() > i2.getProximityDistance())
            {
                return false;
            }
            else
            {
                // Both objects have the same distance.  This most likely means they're two faces of the same object.
                // They may also be faces on different objects with exactly the same distance (like HUD objects).
                // We don't actually care what the sort order is for this case, as long as it's stable and doesn't change when you enable/disable media.
                // Comparing the impl pointers gives a completely arbitrary ordering, but it will be stable.
                // CF-DEVIATION: no pointers in C#; the impl's creation serial gives the same stable arbitrary order.
                return (i1.mSerial < i2.mSerial);
            }
        }

        // std::list::sort / std::stable_sort with a strict-weak-ordering "less": a stable merge sort.
        private static void StableSort(List<LLViewerMediaImpl> list, Func<LLViewerMediaImpl, LLViewerMediaImpl, bool> less)
        {
            if (list.Count < 2) return;
            LLViewerMediaImpl[] a = list.ToArray();
            LLViewerMediaImpl[] tmp = new LLViewerMediaImpl[a.Length];
            for (int width = 1; width < a.Length; width *= 2)
            {
                for (int lo = 0; lo < a.Length; lo += 2 * width)
                {
                    int mid = Math.Min(lo + width, a.Length), hi = Math.Min(lo + 2 * width, a.Length);
                    int i = lo, j = mid, k = lo;
                    while (i < mid && j < hi) tmp[k++] = less(a[j], a[i]) ? a[j++] : a[i++];
                    while (i < mid) tmp[k++] = a[i++];
                    while (j < hi) tmp[k++] = a[j++];
                }
                LLViewerMediaImpl[] t = a; a = tmp; tmp = t;
            }
            list.Clear();
            list.AddRange(a);
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public static void onIdle()
        {
            getInstance().updateMedia();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void updateMedia()
        {
            // The PluginInstancesTotal control's change signal (initSingleton's mMaxInstancesConnection).
            int total = gSavedSettings.getS32("PluginInstancesTotal");
            if (total != mLastPluginInstancesTotal)
            {
                mLastPluginInstancesTotal = total;
                setMaxInstances(total);
            }

            // Enable/disable the plugin read thread
            // CF-DEVIATION: no plugin processes, so PluginUseReadThread has nothing to switch.

            // SL-16418 We can't call LLViewerMediaImpl->update() if we are in the state of shutting down.
            // (the media thread stops instead; see MediaService)

            // HACK: we always try to keep a spare running webkit plugin around to improve launch times.
            // 2017-04-19 Removed CP - this doesn't appear to buy us much and consumes a lot of resources so
            // removing it for now.
            //createSpareBrowserMediaSource();

            mAnyMediaShowing = false;
            mAnyMediaPlaying = false;

            {
                // update() may add or remove impls: iterate a copy (Firestorm's iterator is advanced before the call).
                foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList.ToArray())
                {
                    pimpl.update();
                    pimpl.calculateInterest();
                }
            }

            // Let the spare media source actually launch
            // CF-PORT-NEXT(MEDIA): the spare browser media source (disabled in Firestorm too).

            {
                // Sort the static instance list using our interest criteria
                StableSort(sViewerMediaImplList, priorityComparitor);
            }

            double total_cpu = 0.0f;
            int impl_count_total = 0;
            int impl_count_interest_low = 0;
            int impl_count_interest_normal = 0;

            List<LLViewerMediaImpl> proximity_order = new List<LLViewerMediaImpl>();

            bool inworld_media_enabled = gSavedSettings.getBOOL("AudioStreamingMedia");
            uint max_normal = gSavedSettings.getU32("PluginInstancesNormal");
            uint max_low = gSavedSettings.getU32("PluginInstancesLow");
            float max_cpu = gSavedSettings.getF32("PluginInstancesCPULimit");
            // Setting max_cpu to 0.0 disables CPU usage checking.
            bool check_cpu_usage = (max_cpu != 0.0f);

            LLViewerMediaImpl lowest_interest_loadable = null;

            // Notes on tweakable params:
            // max_instances must be set high enough to allow the various instances used in the UI (for the help browser, search, etc.) to be loaded.
            // If max_normal + max_low is less than max_instances, things will tend to get unloaded instead of being set to slideshow.

            {
                foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList.ToArray())
                {
                    EPriority new_priority = EPriority.PRIORITY_NORMAL;

                    if (pimpl.isForcedUnloaded() || (impl_count_total >= mMaxIntances))
                    {
                        // Never load muted or failed impls.
                        // Hard limit on the number of instances that will be loaded at one time
                        new_priority = EPriority.PRIORITY_UNLOADED;
                    }
                    else if (!pimpl.getVisible())
                    {
                        new_priority = EPriority.PRIORITY_HIDDEN;
                    }
                    else if (pimpl.hasFocus())
                    {
                        new_priority = EPriority.PRIORITY_HIGH;
                        impl_count_interest_normal++;   // count this against the count of "normal" instances for priority purposes
                    }
                    else if (pimpl.getUsedInUI())
                    {
                        new_priority = EPriority.PRIORITY_NORMAL;
                        impl_count_interest_normal++;
                    }
                    else if (pimpl.isParcelMedia())
                    {
                        new_priority = EPriority.PRIORITY_NORMAL;
                        impl_count_interest_normal++;
                    }
                    else
                    {
                        // Look at interest and CPU usage for instances that aren't in any of the above states.

                        // Heuristic -- if the media texture's approximate screen area is less than 1/4 of the native area of the texture,
                        // turn it down to low instead of normal.  This may downsample for plugins that support it.
                        bool media_is_small = false;
                        double approximate_interest = pimpl.getApproximateTextureInterest();
                        if (approximate_interest == 0.0f)
                        {
                            // this media has no current size, which probably means it's not loaded.
                            media_is_small = true;
                        }
                        else if (pimpl.getInterest() < (approximate_interest / 4))
                        {
                            media_is_small = true;
                        }

                        if (pimpl.getInterest() == 0.0f)
                        {
                            // This media is completely invisible, due to being outside the view frustrum or out of range.
                            new_priority = EPriority.PRIORITY_HIDDEN;
                        }
                        else if (check_cpu_usage && (total_cpu > max_cpu))
                        {
                            // Higher priority plugins have already used up the CPU budget.  Set remaining ones to slideshow priority.
                            new_priority = EPriority.PRIORITY_SLIDESHOW;
                        }
                        else if ((impl_count_interest_normal < (int)max_normal) && !media_is_small)
                        {
                            // Up to max_normal inworld get normal priority
                            new_priority = EPriority.PRIORITY_NORMAL;
                            impl_count_interest_normal++;
                        }
                        else if (impl_count_interest_low + impl_count_interest_normal < (int)max_low + (int)max_normal)
                        {
                            // The next max_low inworld get turned down
                            new_priority = EPriority.PRIORITY_LOW;
                            impl_count_interest_low++;

                            // Set the low priority size for downsampling to approximately the size the texture is displayed at.
                            {
                                float approximate_interest_dimension = (float)Math.Sqrt(pimpl.getInterest());

                                pimpl.setLowPrioritySizeLimit(ll_round(approximate_interest_dimension));
                            }
                        }
                        else
                        {
                            // Any additional impls (up to max_instances) get very infrequent time
                            new_priority = EPriority.PRIORITY_SLIDESHOW;
                        }
                    }

                    if (!pimpl.getUsedInUI() && (new_priority != EPriority.PRIORITY_UNLOADED))
                    {
                        // This is a loadable inworld impl -- the last one in the list in this class defines the lowest loadable interest.
                        lowest_interest_loadable = pimpl;

                        impl_count_total++;
                    }

                    // Overrides if the window is minimized or we lost focus (taking care
                    // not to accidentally "raise" the priority either)
                    if (!MediaService.WindowActive /* viewer window minimized? */
                        && new_priority > EPriority.PRIORITY_HIDDEN)
                    {
                        new_priority = EPriority.PRIORITY_HIDDEN;
                    }
                    else if (!MediaService.AppHasFocus /* viewer window lost focus? */
                             && new_priority > EPriority.PRIORITY_LOW)
                    {
                        new_priority = EPriority.PRIORITY_LOW;
                    }

                    if (!inworld_media_enabled)
                    {
                        // If inworld media is locked out, force all inworld media to stay unloaded.
                        if (!pimpl.getUsedInUI())
                        {
                            new_priority = EPriority.PRIORITY_UNLOADED;
                        }
                    }
                    // update the audio stream here as well
                    // CF-DEVIATION: the parcel audio stream part runs on the parcel music thread
                    // (Audio/ParcelMusic.cs LLViewerMediaMusic.updateMediaMusic), which owns FMOD.

                    pimpl.setPriority(new_priority);

                    if (pimpl.getUsedInUI())
                    {
                        // Any impls used in the UI should not be in the proximity list.
                        pimpl.mProximity = -1;
                    }
                    else
                    {
                        proximity_order.Add(pimpl);
                    }

                    total_cpu += pimpl.getCPUUsage();

                    if (!pimpl.getUsedInUI() && pimpl.hasMedia())
                    {
                        mAnyMediaShowing = true;
                    }

                    if (!pimpl.getUsedInUI() && pimpl.hasMedia() && (pimpl.isMediaPlaying() || !pimpl.isMediaTimeBased()))
                    {
                        // consider visible non-timebased media as playing
                        mAnyMediaPlaying = true;
                    }
                }
            }

            // Re-calculate this every time.
            sLowestLoadableImplInterest = 0.0f;

            // Only do this calculation if we've hit the impl count limit -- up until that point we always need to load media data.
            if (lowest_interest_loadable != null && (impl_count_total >= mMaxIntances))
            {
                // Get the interest value of this impl's object for use by isInterestingEnough
                MediaObject @object = lowest_interest_loadable.getSomeObject();
                if (@object != null)
                {
                    // NOTE: Don't use getMediaInterest() here.  We want the pixel area, not the total media interest,
                    //      so that we match up with the calculation done in LLMediaDataClient.
                    sLowestLoadableImplInterest = @object.getPixelArea();
                }
            }

            bool perf_debug = gSavedSettings.getBOOL("MediaPerformanceManagerDebug");
            if (perf_debug)
            {
                // Give impls the same ordering as the priority list
                // they're already in the right order for this.
            }
            else
            {
                // Use a distance-based sort for proximity values.
                StableSort(proximity_order, proximity_comparitor);
            }

            // Transfer the proximity order to the proximity fields in the objects.
            for (int i = 0; i < proximity_order.Count; i++)
            {
                proximity_order[i].mProximity = i;
            }
        }

        internal static int ll_round(float a) => (int)Math.Floor(a + 0.5f);

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool isAnyMediaShowing() => mAnyMediaShowing;

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool isAnyMediaPlaying() => mAnyMediaPlaying;

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setAllMediaEnabled(bool val)
        {
            // Set "tentative" autoplay first.  We need to do this here or else
            // re-enabling won't start up the media below.
            gSavedSettings.setBOOL("MediaTentativeAutoPlay", val);

            // Then
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList.ToArray())
            {
                if (!pimpl.getUsedInUI())
                {
                    pimpl.setDisabled(!val);
                }
            }

            // Also do Parcel Media and Parcel Audio
            if (val)
            {
                if (!isParcelMediaPlaying() && hasParcelMedia())
                {
                    if (gSavedSettings.getBOOL("MediaEnableFilter"))
                        LLViewerParcelMedia.getInstance().filterMediaUrl(LLViewerParcelMedia.getAgentParcel());
                    else
                        LLViewerParcelMedia.getInstance().play(LLViewerParcelMedia.getAgentParcel());
                }
            }
            else
            {
                // This actually unloads the impl, as opposed to "stop"ping the media
                LLViewerParcelMedia.getInstance().stop();
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setAllMediaPaused(bool val)
        {
            // Set "tentative" autoplay first.  We need to do this here or else
            // re-enabling won't start up the media below.
            gSavedSettings.setBOOL("MediaTentativeAutoPlay", !val);

            // Then
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList.ToArray())
            {
                if (!pimpl.getUsedInUI())
                {
                    // upause/pause time based media, enable/disable any other
                    if (!val)
                    {
                        pimpl.setDisabled(val);
                        if (pimpl.isMediaTimeBased() && pimpl.isMediaPaused())
                        {
                            pimpl.play();
                        }
                    }
                    else if (pimpl.isMediaTimeBased() && pimpl.mMediaSource != null && (pimpl.isMediaPlaying() || pimpl.isMediaPaused()))
                    {
                        pimpl.pause();
                    }
                    else
                    {
                        pimpl.setDisabled(val);
                    }
                }
            }

            LLParcel agent_parcel = LLViewerParcelMedia.getAgentParcel();

            // Also do Parcel Media and Parcel Audio
            if (!val)
            {
                if (!isParcelMediaPlaying() && hasParcelMedia())
                {
                    LLViewerParcelMedia.getInstance().play(agent_parcel);
                }

                // CF-DEVIATION: the parcel audio stream part runs on the parcel music thread (ParcelMusic.cs)
            }
            else
            {
                // This actually unloads the impl, as opposed to "stop"ping the media
                LLViewerParcelMedia.getInstance().stop();
                // CF-DEVIATION: stopInternetStreamWithAutoFade runs on the parcel music thread (ParcelMusic.cs)
            }

            // remove play choice for current parcel
            if (agent_parcel != null && LLViewerParcelMedia.HasAgentRegion())
            {
                LLViewerParcelAskPlay.getInstance().resetSetting(LLViewerParcelMedia.RegionKey(), agent_parcel.getLocalID());
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public static bool isParcelMediaPlaying()
        {
            LLViewerMediaImpl media = LLViewerParcelMedia.getInstance().getParcelMedia();
            return (hasParcelMedia() && media != null && media.hasMedia());
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        public void onAuthSubmit(LLUUID media_id, bool ok, string username, string password)
        {
            LLViewerMediaImpl impl = getMediaImplFromTextureID(media_id);
            if (impl != null)
            {
                IMediaPlugin media = impl.getMediaPlugin();
                if (media != null)
                {
                    if (ok)
                    {
                        media.sendAuthResponse(true, username, password);
                    }
                    else
                    {
                        media.sendAuthResponse(false, "", "");
                    }
                }
            }
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        public void clearAllCookies()
        {
            // Clear all cookies for all plugins
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.mMediaSource != null)
                {
                    pimpl.mMediaSource.clear_cookies();
                }
            }
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        public void clearAllCaches()
        {
            // Clear all plugins' caches
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                pimpl.clearCache();
            }
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        public void setCookiesEnabled(bool enabled)
        {
            // Set the "cookies enabled" flag for all loaded plugins
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.mMediaSource != null)
                {
                    pimpl.mMediaSource.cookies_enabled(enabled);
                }
            }
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        public void setProxyConfig(bool enable, string host, int port)
        {
            // Set the proxy config for all loaded plugins
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.mMediaSource != null)
                {
                    pimpl.mMediaSource.proxy_setup(enable, host, port);
                }
            }
        }

        // CF-PORT-NEXT(MEDIA): getHeaders / getHttpHeaders / parseRawCookie / getOpenIDCookie / setOpenIDCookie /
        // openIDSetup / openIDCookieResponse (the OpenID web-profile cookie) are not ported yet.

        /////////////////////////////////////////////////////////////////////////////////////////
        public void proxyWindowOpened(string target, string uuid)
        {
            if (string.IsNullOrEmpty(uuid))
                return;

            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.mMediaSource != null && pimpl.mMediaSource.pluginSupportsMediaBrowser())
                {
                    pimpl.mMediaSource.proxyWindowOpened(target, uuid);
                }
            }
        }

        /////////////////////////////////////////////////////////////////////////////////////////
        public void proxyWindowClosed(string uuid)
        {
            if (string.IsNullOrEmpty(uuid))
                return;

            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (pimpl.mMediaSource != null && pimpl.mMediaSource.pluginSupportsMediaBrowser())
                {
                    pimpl.mMediaSource.proxyWindowClosed(uuid);
                }
            }
        }

        // CF-PORT-NEXT(MEDIA): createSpareBrowserMediaSource / getSpareBrowserMediaSource.

        public bool hasInWorldMedia()
        {
            // This should be quick, because there should be very few non-in-world-media impls
            foreach (LLViewerMediaImpl pimpl in sViewerMediaImplList)
            {
                if (!pimpl.getUsedInUI() && !pimpl.isParcelMedia())
                {
                    // Found an in-world media impl
                    return true;
                }
            }
            return false;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public static bool hasParcelMedia()
        {
            return !string.IsNullOrEmpty(LLViewerParcelMedia.getInstance().getURL());
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void onTeleportFinished()
        {
            // On teleport, clear this setting (i.e. set it to true)
            gSavedSettings.setBOOL("MediaTentativeAutoPlay", true);

            LLViewerMediaImpl.sMimeTypesFailed.Clear();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setOnlyAudibleMediaTextureID(LLUUID texture_id)
        {
            sOnlyAudibleTextureID = texture_id;
            sForceUpdate = true;
        }

        internal static LLUUID OnlyAudibleTextureID => sOnlyAudibleTextureID;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // LLViewerMediaImpl
    //////////////////////////////////////////////////////////////////////////////////////////
    public sealed class LLViewerMediaImpl : LLViewerMediaEventEmitter, IMediaPluginOwner
    {
        public enum EMediaNavState
        {
            MEDIANAVSTATE_NONE,                                     // State is outside what we need to track for navigation.
            MEDIANAVSTATE_BEGUN,                                    // a MEDIA_EVENT_NAVIGATE_BEGIN has been received which was not server-directed
            MEDIANAVSTATE_FIRST_LOCATION_CHANGED,                   // first LOCATION_CHANGED event after a non-server-directed BEGIN
            MEDIANAVSTATE_FIRST_LOCATION_CHANGED_SPURIOUS,          // Same as above, but the new URL is identical to the previously navigated URL.
            MEDIANAVSTATE_COMPLETE_BEFORE_LOCATION_CHANGED,         // we received a NAVIGATE_COMPLETE event before the first LOCATION_CHANGED
            MEDIANAVSTATE_COMPLETE_BEFORE_LOCATION_CHANGED_SPURIOUS,// Same as above, but the new URL is identical to the previously navigated URL.
            MEDIANAVSTATE_SERVER_SENT,                              // server-directed nav has been requested, but MEDIA_EVENT_NAVIGATE_BEGIN hasn't been received yet
            MEDIANAVSTATE_SERVER_BEGUN,                             // MEDIA_EVENT_NAVIGATE_BEGIN has been received which was server-directed
            MEDIANAVSTATE_SERVER_FIRST_LOCATION_CHANGED,            // first LOCATION_CHANGED event after a server-directed BEGIN
            MEDIANAVSTATE_SERVER_COMPLETE_BEFORE_LOCATION_CHANGED   // we received a NAVIGATE_COMPLETE event before the first LOCATION_CHANGED
        }

        private const string HTTP_CONTENT_TEXT_HTML = "text/html";

        internal static readonly List<string> sMimeTypesFailed = new List<string>();
        private static long sNextSerial;

        private static MediaSettings gSavedSettings => MediaService.gSavedSettings;

        internal readonly long mSerial = ++sNextSerial;

        // ---- members (llviewermedia.h order) ----
        internal MediaPluginProxy mMediaSource;
        internal int mMediaWidth;
        internal int mMediaHeight;
        internal bool mMediaAutoScale;
        internal bool mMediaLoop;
        private bool mNeedsNewTexture = true;
        private bool mSuspendUpdates;
        private bool mVisible = true;
        private string mLastSetCursor = "arrow";
        private EMediaNavState mMediaNavState = EMediaNavState.MEDIANAVSTATE_NONE;
        private double mInterest;
        private bool mUsedInUI;
        private bool mHasFocus;
        private EPriority mPriority = EPriority.PRIORITY_UNLOADED;
        private bool mNavigateRediscoverType;
        internal bool mNavigateServerRequest;
        private bool mMediaSourceFailed;
        private float mRequestedVolume = 1.0f;
        private float mPreviousVolume = 1.0f;
        private bool mIsMuted;
        internal bool mNeedsMuteCheck;
        private EMediaStatus mPreviousMediaState = EMediaStatus.MEDIA_NONE;
        private double mPreviousMediaTime;
        private bool mIsDisabled;
        private bool mIsParcelMedia;
        internal int mProximity = -1;
        private double mProximityDistance;
        private double mProximityCamera;
        internal bool mMediaAutoPlay;
        private bool mInNearbyMediaList;
        private bool mClearCache;
        private LLColor4 mBackgroundColor = LLColor4.white;
        private bool mNavigateSuspended;
        private bool mNavigateSuspendedDeferred;
        private bool mIsUpdated;
        private bool mTrustedBrowser;
        private double mZoomFactor = 1.0;
        private bool mCleanBrowser;
        private string mMimeProbe;   // the pending mime probe's request id (null = none): mMimeProbe.expired()
        private string mTarget = "";
        private LLUUID mTextureId = LLUUID.Null;
        internal string mMediaURL = "";
        private string mHomeURL = "";
        private string mHomeMimeType = "";      // forced mime type for home url
        private string mMimeType = "";
        private string mCurrentMediaURL = "";   // The most current media url from the plugin (via the "location changed" or "navigate complete" events).
        private string mCurrentMimeType = "";   // The MIME type that caused the currently loaded plugin to be loaded.
        internal string mMediaEntryURL = "";
        private int mLastMouseX;    // save the last mouse coord we get, so when we lose capture we can simulate a mouseup at that point.
        private int mLastMouseY;
        private readonly List<MediaObject> mObjectList = new List<MediaObject>();
        private bool mTexturePlaying;   // LLViewerMediaTexture::setPlaying, as last sent to IFaceMediaSink

        //////////////////////////////////////////////////////////////////////////////////////////
        public LLViewerMediaImpl(LLUUID texture_id, int media_width, int media_height, bool media_auto_scale, bool media_loop)
        {
            mMediaWidth = media_width;
            mMediaHeight = media_height;
            mMediaAutoScale = media_auto_scale;
            mMediaLoop = media_loop;

            // Set up the mute list observer if it hasn't been set up already.
            // CF-PORT-NEXT(MEDIA): LLMuteList observer -> LLViewerMedia::muteListChanged (see LLViewerMedia.IsMuted).

            LLViewerMedia.sViewerMediaImplList.Add(this); // add_media_impl

            setTextureID(texture_id);

            // connect this media_impl to the media texture, creating it if it doesn't exist.0
            // CF-DEVIATION: no LLViewerMediaTexture here; the host's texture is named by mTextureId.
        }

        /// <summary>~LLViewerMediaImpl (C# has no destructor to run it; call when the impl is dropped).</summary>
        public void destroy()
        {
            destroyMediaSource();

            setTextureID(LLUUID.Null);
            LLViewerMedia.sViewerMediaImplList.Remove(this); // remove_media_impl
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void emitEvent(IMediaPlugin plugin, EMediaEvent ev)
        {
            // Broadcast to observers using the superclass version
            base.emitEvent(plugin, ev);
            LLViewerMedia.RaiseEmitted(this, ev);

            // If this media is on one or more LLVOVolume objects, tell them about the event as well.
            foreach (MediaObject self in mObjectList.ToArray())
            {
                self.mediaEvent(this, plugin, ev);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool initializeMedia(string mime_type)
        {
            bool mimeTypeChanged = (mMimeType != mime_type);
            bool pluginChanged = (LLMIMETypes.implType(mCurrentMimeType) != LLMIMETypes.implType(mime_type));

            if (mMediaSource == null || pluginChanged)
            {
                // We don't have a plugin at all, or the new mime type is handled by a different plugin than the old mime type.
                initializePlugin(mime_type);
            }
            else if (mimeTypeChanged)
            {
                // The same plugin should be able to handle the new media -- just update the stored mime type.
                mMimeType = mime_type;
            }

            return (mMediaSource != null);
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void createMediaSource()
        {
            if (mPriority == EPriority.PRIORITY_UNLOADED)
            {
                // This media shouldn't be created yet.
                return;
            }

            if (!string.IsNullOrEmpty(mMediaURL))
            {
                navigateInternal();
            }
            else if (!string.IsNullOrEmpty(mMimeType))
            {
                if (!initializeMedia(mMimeType))
                {
                    MediaLog.Warn("Media", "Failed to initialize media for mime type " + mMimeType);
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void destroyMediaSource()
        {
            mNeedsNewTexture = true;

            // Tell the viewer media texture it's no longer active
            setTexturePlaying(false);

            cancelMimeTypeProbe();

            if (mMediaSource != null)
            {
                MediaPluginProxy old = mMediaSource;
                mMediaSource = null; // shared pointer
                old.Destroy();
                MediaPlugins.RaiseTexturePluginChanged(mTextureId, 0);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setMediaType(string media_type)
        {
            mMimeType = media_type;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        /*static*/
        private static MediaPluginProxy newSourceFromMediaType(string media_type, IMediaPluginOwner owner, LLUUID texture_id,
            int default_width, int default_height, double zoom_factor, string target = "", bool clean_browser = false)
        {
            string plugin_basename = LLMIMETypes.implType(media_type);
            MediaPluginProxy media_source = null;

            // HACK: we always try to keep a spare running webkit plugin around to improve launch times.
            // CF-PORT-NEXT(MEDIA): the spare browser media source.

            if (string.IsNullOrEmpty(plugin_basename))
            {
                MediaLog.Warn("Media", "Couldn't find plugin for media type " + media_type);
            }
            else
            {
                // CF-DEVIATION: no launcher/plugin executables to look for; the host makes the plugin.
                var request = new MediaPluginRequest
                {
                    PluginType = plugin_basename,
                    MimeType = media_type,
                    TextureId = texture_id,
                    Width = default_width,
                    Height = default_height,
                    ZoomFactor = zoom_factor,
                    Target = target ?? "",
                    CleanBrowser = clean_browser,
                };

                // collect 'cookies enabled' setting from prefs and send to embedded browser
                bool cookies_enabled = gSavedSettings.getBOOL("CookiesEnabled");
                request.CookiesEnabled = cookies_enabled || clean_browser;

                // collect 'javascript enabled' setting from prefs and send to embedded browser
                bool javascript_enabled = gSavedSettings.getBOOL("BrowserJavascriptEnabled");
                request.JavascriptEnabled = javascript_enabled || clean_browser;

                request.WebSecurityDisabled = clean_browser;

                // collect setting indicates if local file access from file URLs is allowed from prefs and send to embedded browser
                bool file_access_from_file_urls = gSavedSettings.getBOOL("BrowserFileAccessFromFileUrls");
                request.FileAccessFromFileUrls = file_access_from_file_urls || clean_browser;

                // As of SL-15559 PDF files do not load in CEF v91 we enable plugins
                // but explicitly disable Flash (PDF support in CEF is now treated as a plugin)
                request.PluginsEnabled = true;

                bool media_plugin_debugging_enabled = gSavedSettings.getBOOL("MediaPluginDebugging");
                request.MediaPluginDebugging = media_plugin_debugging_enabled || clean_browser;

                // need to set agent string here before instance created
                request.UserAgent = LLViewerMedia.getInstance().getCurrentUserAgent();

                // configure and pass proxy setup based on debug settings that are
                // configured by UI in prefs -> setup
                request.ProxyEnabled = gSavedSettings.getBOOL("BrowserProxyEnabled");
                request.ProxyHost = gSavedSettings.getString("BrowserProxyAddress");
                request.ProxyPort = gSavedSettings.getS32("BrowserProxyPort");

                media_source = new MediaPluginProxy(request, owner);
                // media_source->init(...): the host's Create. A launch failure comes back as MEDIA_EVENT_PLUGIN_FAILED_LAUNCH.
                return media_source;
            }
            MediaLog.Warn("Plugin", "plugin initialization failed for mime type: " + media_type);

            if (MediaService.Snapshot != null && MediaService.Snapshot.AgentId.notNull()) // gAgent.isInitialized()
            {
                if (!sMimeTypesFailed.Contains(media_type))
                {
                    JsonValue args = JsonValue.Object().Set("MIME_TYPE", media_type);
                    LLViewerMedia.RaiseNotification("NoPlugin", args);
                    sMimeTypesFailed.Add(media_type);
                }
            }
            return null;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool initializePlugin(string media_type)
        {
            if (mMediaSource != null)
            {
                // Save the previous media source's last set size before destroying it.
                mMediaWidth = mMediaSource.getSetWidth();
                mMediaHeight = mMediaSource.getSetHeight();
                mZoomFactor = mMediaSource.getZoomFactor();
            }

            // Always delete the old media impl first.
            destroyMediaSource();

            // and unconditionally set the mime type
            mMimeType = media_type;

            if (mPriority == EPriority.PRIORITY_UNLOADED)
            {
                // This impl should not be loaded at this time.
                return false;
            }

            // If we got here, we want to ignore previous init failures.
            mMediaSourceFailed = false;

            // Save the MIME type that really caused the plugin to load
            mCurrentMimeType = mMimeType;

            MediaPluginProxy media_source = newSourceFromMediaType(mMimeType, this, mTextureId, mMediaWidth, mMediaHeight, mZoomFactor, mTarget, mCleanBrowser);

            if (media_source != null)
            {
                MediaPluginRequest r = media_source.Request;
                // CF-DEVIATION: the settings below travel with the create request instead of as separate messages
                // before the plugin exists (the host applies them on create).
                // CF-PORT-NEXT(MEDIA): media_source->injectOpenIDCookie();
                r.DisableTimeout = gSavedSettings.getBOOL("DebugPluginDisableTimeout");
                r.Loop = mMediaLoop;
                r.AutoScale = mMediaAutoScale;
                r.UserAgent = LLViewerMedia.getInstance().getCurrentUserAgent();
                r.Focus = mHasFocus;
                r.BackgroundColor = mBackgroundColor;

                if (gSavedSettings.getBOOL("BrowserIgnoreSSLCertErrors"))
                {
                    r.IgnoreSslCertErrors = true;
                }

                // the correct way to deal with certs it to load ours from ca-bundle.crt and append them to the ones
                // Qt/WebKit loads from your system location.
                // CF-DEVIATION: the host knows the CA bundle path (addCertificateFilePath is the host's).

                if (mClearCache)
                {
                    mClearCache = false;
                    r.ClearCacheOnCreate = true;
                }

                mMediaSource = media_source;
                media_source.Launch();
                MediaPlugins.RaiseTexturePluginChanged(mTextureId, r.Id);
                updateVolume();

                return true;
            }

            // Make sure the timer doesn't try re-initing this plugin repeatedly until something else changes.
            mMediaSourceFailed = true;

            return false;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void loadURI()
        {
            if (mMediaSource != null)
            {
                // trim whitespace from front and back of URL - fixes EXT-5363
                mMediaURL = (mMediaURL ?? "").Trim();

                // URI often comes unescaped
                string uri = LLURIUtil.escapePathAndData(mMediaURL);
                {
                    // Do not log the query parts
                    LLURI u = new LLURI(uri);
                    string sanitized_uri = (string.IsNullOrEmpty(u.EscapedQuery) ? uri : u.Scheme + "://" + u.Authority + u.EscapedPath);
                    MediaLog.Info("Media", "Asking media source to load URI: " + sanitized_uri);
                }

                mMediaSource.loadURI(uri);

                // A non-zero mPreviousMediaTime means that either this media was previously unloaded by the priority code while playing/paused,
                // or a seek happened before the media loaded.  In either case, seek to the saved time.
                if (mPreviousMediaTime != 0.0f)
                {
                    seek((float)mPreviousMediaTime);
                }

                if (mPreviousMediaState == EMediaStatus.MEDIA_PLAYING)
                {
                    // This media was playing before this instance was unloaded.
                    start();
                }
                else if (mPreviousMediaState == EMediaStatus.MEDIA_PAUSED)
                {
                    // This media was paused before this instance was unloaded.
                    pause();
                }
                else
                {
                    // No relevant previous media play state -- if we're loading the URL, we want to start playing.
                    start();
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void executeJavaScript(string code)
        {
            if (mMediaSource != null)
            {
                mMediaSource.executeJavaScript(code);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setSize(int width, int height)
        {
            mMediaWidth = width;
            mMediaHeight = height;
            if (mMediaSource != null)
            {
                mMediaSource.setSize(width, height);
            }
        }

        // CF-PORT-NEXT(MEDIA): showNotification / hideNotification / getCurrentNotification (LLNotificationPtr held for
        // the media UI's notification bar).
        public void hideNotification()
        {
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void play()
        {
            // If the media source isn't there, try to initialize it and load an URL.
            if (mMediaSource == null)
            {
                if (!initializeMedia(mMimeType))
                {
                    // This may be the case where the plugin's priority is PRIORITY_UNLOADED
                    return;
                }

                // Only do this if the media source was just loaded.
                loadURI();
            }

            // always start the media
            start();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void stop()
        {
            if (mMediaSource != null)
            {
                mMediaSource.stop();
                // destroyMediaSource();
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void pause()
        {
            if (mMediaSource != null)
            {
                mMediaSource.pause();
            }
            else
            {
                mPreviousMediaState = EMediaStatus.MEDIA_PAUSED;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void start()
        {
            if (mMediaSource != null)
            {
                mMediaSource.start();
            }
            else
            {
                mPreviousMediaState = EMediaStatus.MEDIA_PLAYING;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void seek(float time)
        {
            if (mMediaSource != null)
            {
                mMediaSource.seek(time);
            }
            else
            {
                // Save the seek time to be set when the media is loaded.
                mPreviousMediaTime = time;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void skipBack(float step_scale)
        {
            if (mMediaSource != null)
            {
                if (mMediaSource.pluginSupportsMediaTime())
                {
                    double back_step = mMediaSource.getCurrentTime() - (mMediaSource.getDuration() * step_scale);
                    if (back_step < 0.0)
                    {
                        back_step = 0.0;
                    }
                    mMediaSource.seek((float)back_step);
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void skipForward(float step_scale)
        {
            if (mMediaSource != null)
            {
                if (mMediaSource.pluginSupportsMediaTime())
                {
                    double forward_step = mMediaSource.getCurrentTime() + (mMediaSource.getDuration() * step_scale);
                    if (forward_step > mMediaSource.getDuration())
                    {
                        forward_step = mMediaSource.getDuration();
                    }
                    mMediaSource.seek((float)forward_step);
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setVolume(float volume)
        {
            mRequestedVolume = volume;
            updateVolume();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setMute(bool mute)
        {
            if (mute)
            {
                mPreviousVolume = mRequestedVolume;
                setVolume(0.0f);
            }
            else
            {
                setVolume(mPreviousVolume);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void updateVolume()
        {
            if (mMediaSource != null)
            {
                // always scale the volume by the global media volume
                float volume = mRequestedVolume * LLViewerMedia.getInstance().getVolume();

                if (mProximityCamera > 0)
                {
                    float media_rolloff_min = gSavedSettings.getF32("MediaRollOffMin");
                    float media_rolloff_max = gSavedSettings.getF32("MediaRollOffMax");
                    float media_rolloff_rate = gSavedSettings.getF32("MediaRollOffRate");
                    if (mProximityCamera > media_rolloff_max)
                    {
                        volume = 0;
                    }
                    else if (mProximityCamera > media_rolloff_min)
                    {
                        // attenuated_volume = 1 / (roll_off_rate * (d - min))^2
                        // the +1 is there so that for distance 0 the volume stays the same
                        double adjusted_distance = mProximityCamera - media_rolloff_min;
                        double attenuation = 1.0 + (media_rolloff_rate * adjusted_distance);
                        attenuation = 1.0 / (attenuation * attenuation);
                        // the attenuation multiplier should never be more than one since that would increase volume
                        volume = volume * (float)Math.Min(1.0, attenuation);
                    }
                }

                LLUUID only = LLViewerMedia.OnlyAudibleTextureID;
                if (only == LLUUID.Null || only == mTextureId)
                {
                    mMediaSource.setVolume(volume);
                }
                else
                {
                    mMediaSource.setVolume(0.0f);
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public float getVolume() => mRequestedVolume;

        //////////////////////////////////////////////////////////////////////////////////////////
        public void focus(bool focus)
        {
            mHasFocus = focus;

            if (mMediaSource != null)
            {
                // call focus just for the hell of it, even though this apopears to be a nop
                mMediaSource.focus(focus);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool hasFocus()
        {
            // FIXME: This might be able to be a bit smarter by hooking into LLViewerMediaFocus, etc.
            return mHasFocus;
        }

        public string getCurrentMediaURL()
        {
            if (!string.IsNullOrEmpty(mCurrentMediaURL))
            {
                return mCurrentMediaURL;
            }

            return mMediaURL;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void clearCache()
        {
            if (mMediaSource != null)
            {
                mMediaSource.clear_cache();
            }
            else
            {
                mClearCache = true;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setPageZoomFactor(double factor)
        {
            if (mMediaSource != null && factor != mZoomFactor)
            {
                mZoomFactor = factor;
                mMediaSource.set_page_zoom_factor(factor);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void mouseDown(int x, int y, uint mask, int button = 0)
        {
            scaleMouse(ref x, ref y);
            mLastMouseX = x;
            mLastMouseY = y;
            if (mMediaSource != null)
            {
                mMediaSource.mouseEvent(EMouseEventType.MOUSE_EVENT_DOWN, button, x, y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void mouseUp(int x, int y, uint mask, int button = 0)
        {
            scaleMouse(ref x, ref y);
            mLastMouseX = x;
            mLastMouseY = y;
            if (mMediaSource != null)
            {
                mMediaSource.mouseEvent(EMouseEventType.MOUSE_EVENT_UP, button, x, y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void mouseMove(int x, int y, uint mask)
        {
            scaleMouse(ref x, ref y);
            mLastMouseX = x;
            mLastMouseY = y;
            if (mMediaSource != null)
            {
                mMediaSource.mouseEvent(EMouseEventType.MOUSE_EVENT_MOVE, 0, x, y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //static
        private void scaleTextureCoords(LLVector2 texture_coords, out int x, out int y)
        {
            float texture_x = texture_coords.X;
            float texture_y = texture_coords.Y;

            // Deal with repeating textures by wrapping the coordinates into the range [0, 1.0)
            texture_x = texture_x % 1.0f;
            if (texture_x < 0.0f)
                texture_x = 1.0f + texture_x;

            texture_y = texture_y % 1.0f;
            if (texture_y < 0.0f)
                texture_y = 1.0f + texture_y;

            // scale x and y to texel units.
            x = LLViewerMedia.ll_round(texture_x * mMediaSource.getTextureWidth());
            y = LLViewerMedia.ll_round((1.0f - texture_y) * mMediaSource.getTextureHeight());

            // Adjust for the difference between the actual texture height and the amount of the texture in use.
            y -= (mMediaSource.getTextureHeight() - mMediaSource.getHeight());
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void mouseDown(LLVector2 texture_coords, uint mask, int button = 0)
        {
            if (mMediaSource != null)
            {
                scaleTextureCoords(texture_coords, out int x, out int y);

                mouseDown(x, y, mask, button);
            }
        }

        public void mouseUp(LLVector2 texture_coords, uint mask, int button = 0)
        {
            if (mMediaSource != null)
            {
                scaleTextureCoords(texture_coords, out int x, out int y);

                mouseUp(x, y, mask, button);
            }
        }

        public void mouseMove(LLVector2 texture_coords, uint mask)
        {
            if (mMediaSource != null)
            {
                scaleTextureCoords(texture_coords, out int x, out int y);

                mouseMove(x, y, mask);
            }
        }

        public void mouseDoubleClick(LLVector2 texture_coords, uint mask)
        {
            if (mMediaSource != null)
            {
                scaleTextureCoords(texture_coords, out int x, out int y);

                mouseDoubleClick(x, y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void mouseDoubleClick(int x, int y, uint mask, int button = 0)
        {
            scaleMouse(ref x, ref y);
            mLastMouseX = x;
            mLastMouseY = y;
            if (mMediaSource != null)
            {
                mMediaSource.mouseEvent(EMouseEventType.MOUSE_EVENT_DOUBLE_CLICK, button, x, y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void scrollWheel(LLVector2 texture_coords, int scroll_x, int scroll_y, uint mask)
        {
            if (mMediaSource != null)
            {
                scaleTextureCoords(texture_coords, out int x, out int y);

                scrollWheel(x, y, scroll_x, scroll_y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void scrollWheel(int x, int y, int scroll_x, int scroll_y, uint mask)
        {
            scaleMouse(ref x, ref y);
            mLastMouseX = x;
            mLastMouseY = y;
            if (mMediaSource != null)
            {
                mMediaSource.scrollEvent(x, y, scroll_x, scroll_y, mask);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void onMouseCaptureLost()
        {
            if (mMediaSource != null)
            {
                mMediaSource.mouseEvent(EMouseEventType.MOUSE_EVENT_UP, 0, mLastMouseX, mLastMouseY, 0);
            }
        }

        // CF-PORT-NEXT(MEDIA): handleMouseUp / mouseCapture / hasMouseCapture (gFocusMgr mouse capture) belong to the
        // media focus UI; it calls onMouseCaptureLost when capture ends.

        //////////////////////////////////////////////////////////////////////////////////////////
        public void updateJavascriptObject()
        {
            // Removed as not implemented in CEF embedded browser (update() no longer calls it; see MAINT-8194).
            // CF-PORT-NEXT(MEDIA): the agent location/region/maturity values it sends are not in the media snapshot.
            if (mMediaSource != null)
            {
                bool enable = gSavedSettings.getBOOL("BrowserEnableJSObject");
                if (!enable)
                {
                    return; //no need to go further.
                }
                mMediaSource.jsEnableObject(enable);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public string getName()
        {
            if (mMediaSource != null)
            {
                return mMediaSource.getMediaName();
            }

            return "";
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateBack()
        {
            if (mMediaSource != null)
            {
                mMediaSource.browse_back();
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateForward()
        {
            if (mMediaSource != null)
            {
                mMediaSource.browse_forward();
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateReload()
        {
            navigateTo(getCurrentMediaURL(), "", true, false);
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateHome()
        {
            bool rediscover_mimetype = string.IsNullOrEmpty(mHomeMimeType);
            navigateTo(mHomeURL, mHomeMimeType, rediscover_mimetype, false);
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void unload()
        {
            // Unload the media impl and clear its state.
            destroyMediaSource();
            resetPreviousMediaState();
            mMediaURL = "";
            mMimeType = "";
            mCurrentMediaURL = "";
            mCurrentMimeType = "";
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateTo(string url, string mime_type = "", bool rediscover_type = false, bool server_request = false, bool clean_browser = false)
        {
            cancelMimeTypeProbe();

            url = url ?? "";
            if (mMediaURL != url)
            {
                // Don't carry media play state across distinct URLs.
                resetPreviousMediaState();
            }

            // Always set the current URL and MIME type.
            mMediaURL = url;
            mMimeType = mime_type ?? "";
            mCleanBrowser = clean_browser;

            // Clear the current media URL, since it will no longer be correct.
            mCurrentMediaURL = "";

            // if mime type discovery was requested, we'll need to do it when the media loads
            mNavigateRediscoverType = rediscover_type;

            // and if this was a server request, the navigate on load will also need to be one.
            mNavigateServerRequest = server_request;

            // An explicit navigate resets the "failed" flag.
            mMediaSourceFailed = false;

            if (mPriority == EPriority.PRIORITY_UNLOADED)
            {
                // Helpful to have media urls in log file. Shouldn't be spammy.
                {
                    // Do not log the query parts
                    LLURI u = new LLURI(url);
                    string sanitized_url = (string.IsNullOrEmpty(u.EscapedQuery) ? url : u.Scheme + "://" + u.Authority + u.EscapedPath);
                    MediaLog.Info("Media", "NOT LOADING media id= " + mTextureId + " url=" + sanitized_url + ", mime_type=" + mime_type);
                }

                // This impl should not be loaded at this time.
                return;
            }

            navigateInternal();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateInternal(bool should_log = true)
        {
            // Helpful to have media urls in log file. Shouldn't be spammy.
            {
                // Do not log the query parts
                LLURI u = new LLURI(mMediaURL);
                string sanitized_url = (string.IsNullOrEmpty(u.EscapedQuery) ? mMediaURL : u.Scheme + "://" + u.Authority + u.EscapedPath);
                if (should_log)
                {
                    MediaLog.Info("Media", "media id= " + mTextureId + " url=" + sanitized_url + ", mime_type=" + mMimeType);
                }
            }

            if (mNavigateSuspended)
            {
                if (should_log || !mNavigateSuspendedDeferred)
                {
                    MediaLog.Warn("Media", "Deferring navigate.");
                }
                mNavigateSuspendedDeferred = true;
                return;
            }

            if (mMimeProbe != null)
            {
                if (should_log)
                {
                    // media periodically suspends and unsuspends (should_log == false),
                    // unsuspend calls this function, it's epxected that sometimes
                    // unsuspend will be attempted while a probe is in flight.
                    MediaLog.Warn("Media", "MIME type probe already in progress -- bailing out.");
                }
                return;
            }

            if (mNavigateServerRequest)
            {
                setNavState(EMediaNavState.MEDIANAVSTATE_SERVER_SENT);
            }
            else
            {
                setNavState(EMediaNavState.MEDIANAVSTATE_NONE);
            }

            // If the caller has specified a non-empty MIME type, look that up in our MIME types list.
            // If we have a plugin for that MIME type, use that instead of attempting auto-discovery.
            // This helps in supporting legacy media content where the server the media resides on returns a bogus MIME type
            // but the parcel owner has correctly set the MIME type in the parcel media settings.

            if (!string.IsNullOrEmpty(mMimeType) && (mMimeType != LLMIMETypes.getDefaultMimeType()))
            {
                string plugin_basename = LLMIMETypes.implType(mMimeType);
                if (!string.IsNullOrEmpty(plugin_basename))
                {
                    // We have a plugin for this mime type
                    mNavigateRediscoverType = false;
                }
            }

            if (mNavigateRediscoverType)
            {
                LLURI uri = new LLURI(mMediaURL);
                string scheme = uri.Scheme;

                if (string.IsNullOrEmpty(scheme) || "http" == scheme || "https" == scheme)
                {
                    mimeDiscoveryCoro(mMediaURL);
                }
                else if ("data" == scheme || "file" == scheme || "about" == scheme)
                {
                    // FIXME: figure out how to really discover the type for these schemes
                    // We use "data" internally for a text/html url for loading the login screen
                    if (initializeMedia(HTTP_CONTENT_TEXT_HTML))
                    {
                        loadURI();
                    }
                }
                else
                {
                    // This catches 'rtsp://' urls
                    if (initializeMedia(scheme))
                    {
                        loadURI();
                    }
                }
            }
            else if (initializeMedia(mMimeType))
            {
                loadURI();
            }
            else if (should_log)
            {
                MediaLog.Warn("Media", "Couldn't navigate to: " + mMediaURL + " as there is no media type for: " + mMimeType);
            }
        }

        /// <summary>
        /// LLViewerMediaImpl::mimeDiscoveryCoro. CF-DEVIATION: the HTTP HEAD runs in the library (MediaHttp.ProbeMime ->
        /// bridge op mime_probe); the answer arrives as a "mime" event on this thread, so there is no coroutine, no
        /// refcount and no postToMainCoro hop (loadURI runs right after initializeMedia, both on the media thread).
        /// </summary>
        private void mimeDiscoveryCoro(string url)
        {
            string probe = null;
            probe = MediaHttp.ProbeMime(url, (ok, mediaType) =>
            {
                if (mMimeProbe != probe) return; // cancelled (cancelMimeTypeProbe / destroyed)
                mMimeProbe = null;

                if (!ok)
                {
                    MediaLog.Warn("Media", "Error retrieving media headers.");
                }

                if (!LLViewerMedia.sViewerMediaImplList.Contains(this))
                {
                    // "LLViewerMediaImpl to be released."
                    return;
                }

                mediaType = mediaType ?? "";
                int idx1 = mediaType.IndexOf(';');
                string mimeType = (idx1 >= 0 ? mediaType.Substring(0, idx1) : mediaType);

                // We now no longer need to check the error code returned from the probe.
                // If we have a mime type, use it.  If not, default to the web plugin and let it handle error reporting.
                // The probe was successful.
                if (string.IsNullOrEmpty(mimeType))
                {
                    // Some sites don't return any content-type header at all.
                    // Treat an empty mime type as text/html.
                    mimeType = HTTP_CONTENT_TEXT_HTML;
                }

                // the call to initializeMedia may disconnect the responder, which will clear mMediaImpl.
                // Make a local copy so we can call loadURI() afterwards.

                if (!string.IsNullOrEmpty(mimeType))
                {
                    if (initializeMedia(mimeType))
                    {
                        loadURI();
                    }
                }
            });
            mMimeProbe = probe;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void navigateStop()
        {
            if (mMediaSource != null)
            {
                mMediaSource.browse_stop();
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        /// <summary>native_key_data: the host's native key data (gViewerWindow->getWindow()->getNativeKeyData()).</summary>
        public bool handleKeyHere(int key, uint mask, JsonValue native_key_data)
        {
            bool result = false;

            if (mMediaSource != null)
            {
                // FIXME: THIS IS SO WRONG.
                // Menu keys should be handled by the menu system and not passed to UI elements, but this is how LLTextEditor and LLLineEditor do it...
                // <FS:Ansariel> FIRE-5479: CTRL-A doesn't work in CEF (the MASK_CONTROL filter is commented out)

                if (!result)
                {
                    result = mMediaSource.keyEvent(EKeyEventType.KEY_EVENT_DOWN, key, mask, native_key_data);
                }
            }

            return result;
        }

        // llkeyboard.h
        private const uint MASK_CONTROL = 0x0001;
        private const int KEY_LEFT = 0x84, KEY_RIGHT = 0x85, KEY_HOME = 0x88, KEY_END = 0x89;

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool handleKeyUpHere(int key, uint mask, JsonValue native_key_data)
        {
            bool result = false;

            if (mMediaSource != null)
            {
                // FIXME: THIS IS SO WRONG.
                // Menu keys should be handled by the menu system and not passed to UI elements, but this is how LLTextEditor and LLLineEditor do it...
                if ((MASK_CONTROL & mask) != 0 && key != KEY_LEFT && key != KEY_RIGHT && key != KEY_HOME && key != KEY_END)
                {
                    result = true;
                }

                if (!result)
                {
                    result = mMediaSource.keyEvent(EKeyEventType.KEY_EVENT_UP, key, mask, native_key_data);
                }
            }

            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool handleUnicodeCharHere(int uni_char, uint current_mask, JsonValue native_key_data)
        {
            bool result = false;

            if (mMediaSource != null)
            {
                // only accept 'printable' characters, sigh...
                if (uni_char >= 32 // discard 'control' characters
                    && uni_char != 127) // SDL thinks this is 'delete' - yuck.
                {
                    mMediaSource.textInput(char.ConvertFromUtf32(uni_char), current_mask, native_key_data);
                }
            }

            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool canNavigateForward()
        {
            bool result = false;
            if (mMediaSource != null)
            {
                result = mMediaSource.getHistoryForwardAvailable();
            }
            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool canNavigateBack()
        {
            bool result = false;
            if (mMediaSource != null)
            {
                result = mMediaSource.getHistoryBackAvailable();
            }
            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void update()
        {
            if (mMediaSource == null)
            {
                if (mPriority == EPriority.PRIORITY_UNLOADED)
                {
                    // This media source should not be loaded.
                }
                else if (mPriority <= EPriority.PRIORITY_SLIDESHOW)
                {
                    // Don't load new instances that are at PRIORITY_SLIDESHOW or below.  They're just kept around to preserve state.
                }
                else if (mMimeProbe != null)
                {
                    // this media source is doing a MIME type probe -- don't try loading it again.
                }
                else
                {
                    // This media may need to be loaded.
                    if (LLViewerMedia.Now() >= LLViewerMedia.sMediaCreateTimerExpiry)
                    {
                        createMediaSource();
                        LLViewerMedia.sMediaCreateTimerExpiry = LLViewerMedia.Now() + LLViewerMedia.LLVIEWERMEDIA_CREATE_DELAY;
                    }
                }
            }
            else
            {
                updateVolume();

                // TODO: this is updated every frame - is this bad?
                // Removing this as part of the post viewer64 media update
                // Removed as not implemented in CEF embedded browser
                // See MAINT-8194 for a more fuller description
                // updateJavascriptObject();
            }

            if (mMediaSource == null)
            {
                return;
            }

            // Make sure a navigate doesn't happen during the idle -- it can cause mMediaSource to get destroyed, which can cause a crash.
            setNavigateSuspended(true);

            mMediaSource.idle();

            setNavigateSuspended(false);

            if (mMediaSource == null)
            {
                return;
            }

            if (mMediaSource.isPluginExited())
            {
                resetPreviousMediaState();
                destroyMediaSource();
                return;
            }

            if (!mMediaSource.textureValid())
            {
                return;
            }

            if (mSuspendUpdates || !mVisible)
            {
                return;
            }

            // preMediaTexUpdate / doMediaTexUpdate
            // CF-DEVIATION: the host renders into the texture itself; what is left here is preMediaTexUpdate's
            // "Since we're updating this texture, we know it's playing.  Tell the texture to do its replacement magic
            // so it gets rendered." (media_tex->setPlaying(true)).
            mNeedsNewTexture = false;
            setTexturePlaying(true);
        }

        private void setTexturePlaying(bool playing)
        {
            if (mTexturePlaying == playing) return;
            mTexturePlaying = playing;
            if (mTextureId.notNull()) MediaPlugins.FaceSink.SetMediaPlaying(mTextureId, playing);
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void updateImagesMediaStreams()
        {
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public LLUUID getMediaTextureID() => mTextureId;

        //////////////////////////////////////////////////////////////////////////////////////////
        public void setVisible(bool visible)
        {
            mVisible = visible;

            if (mVisible)
            {
                if (mMediaSource != null && mMediaSource.isPluginExited())
                {
                    destroyMediaSource();
                }

                if (mMediaSource == null)
                {
                    createMediaSource();
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        private void scaleMouse(ref int mouse_x, ref int mouse_y)
        {
            // #if 0 in Firestorm
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool isMediaTimeBased()
        {
            bool result = false;

            if (mMediaSource != null)
            {
                result = mMediaSource.pluginSupportsMediaTime();
            }

            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool isMediaPlaying()
        {
            bool result = false;

            if (mMediaSource != null)
            {
                EMediaStatus status = mMediaSource.getStatus();
                if (status == EMediaStatus.MEDIA_PLAYING || status == EMediaStatus.MEDIA_LOADING)
                    result = true;
            }

            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public bool isMediaPaused()
        {
            bool result = false;

            if (mMediaSource != null)
            {
                if (mMediaSource.getStatus() == EMediaStatus.MEDIA_PAUSED)
                    result = true;
            }

            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool hasMedia() => mMediaSource != null;

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public void resetPreviousMediaState()
        {
            mPreviousMediaState = EMediaStatus.MEDIA_NONE;
            mPreviousMediaTime = 0.0f;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public void setDisabled(bool disabled, bool forcePlayOnEnable = false)
        {
            if (mIsDisabled != disabled)
            {
                // Only do this on actual state transitions.
                mIsDisabled = disabled;

                if (mIsDisabled)
                {
                    // We just disabled this media.  Clear all state.
                    unload();
                }
                else
                {
                    // We just (re)enabled this media.  Do a navigate if auto-play is in order.
                    if (isAutoPlayable() || forcePlayOnEnable)
                    {
                        navigateTo(mMediaEntryURL, "", true, true);
                    }
                }
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool isForcedUnloaded()
        {
            if (mIsMuted || mMediaSourceFailed || mIsDisabled)
            {
                return true;
            }

            // If this media's class is not supposed to be shown, unload
            if (!shouldShowBasedOnClass() || isObscured())
            {
                return true;
            }

            return false;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool isPlayable()
        {
            if (isForcedUnloaded())
            {
                // All of the forced-unloaded criteria also imply not playable.
                return false;
            }

            if (hasMedia())
            {
                // Anything that's already playing is, by definition, playable.
                return true;
            }

            if (!string.IsNullOrEmpty(mMediaURL))
            {
                // If something has navigated the instance, it's ready to be played.
                return true;
            }

            return false;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        public void handleMediaEvent(IMediaPlugin plugin, EMediaEvent ev)
        {
            bool pass_through = true;
            switch (ev)
            {
                case EMediaEvent.MEDIA_EVENT_CLICK_LINK_NOFOLLOW:
                {
                    string url = plugin.getClickURL();
                    string nav_type = plugin.getClickNavType();
                    // LLURLDispatcher::dispatch(url, nav_type, NULL, mTrustedBrowser);
                    LLViewerMedia.RaiseUrlDispatch(url, nav_type, mTrustedBrowser);
                }
                break;
                case EMediaEvent.MEDIA_EVENT_CLICK_LINK_HREF:
                {
                }
                break;
                case EMediaEvent.MEDIA_EVENT_PLUGIN_FAILED_LAUNCH:
                {
                    // The plugin failed to load properly.  Make sure the timer doesn't retry.
                    // TODO: maybe mark this plugin as not loadable somehow?
                    mMediaSourceFailed = true;

                    // Reset the last known state of the media to defaults.
                    resetPreviousMediaState();

                    // TODO: may want a different message for this case?
                    JsonValue args = JsonValue.Object().Set("PLUGIN", LLMIMETypes.implType(mCurrentMimeType));
                    LLViewerMedia.RaiseNotification("MediaPluginFailed", args);
                }
                break;

                case EMediaEvent.MEDIA_EVENT_PLUGIN_FAILED:
                {
                    // The plugin crashed.
                    mMediaSourceFailed = true;

                    // Reset the last known state of the media to defaults.
                    resetPreviousMediaState();

                    // SJB: This is getting called every frame if the plugin fails to load, continuously respawining the alert!
                    //LLNotificationsUtil::add("MediaPluginFailed", args);
                }
                break;

                case EMediaEvent.MEDIA_EVENT_CURSOR_CHANGED:
                {
                    string cursor = plugin.getCursorName();
                    mLastSetCursor = cursor; // getCursorFromString: the UI maps the name
                }
                break;

                case EMediaEvent.MEDIA_EVENT_FILE_DOWNLOAD:
                {
                }
                break;

                case EMediaEvent.MEDIA_EVENT_NAVIGATE_BEGIN:
                {
                    hideNotification();

                    if (getNavState() == EMediaNavState.MEDIANAVSTATE_SERVER_SENT)
                    {
                        setNavState(EMediaNavState.MEDIANAVSTATE_SERVER_BEGUN);
                    }
                    else
                    {
                        setNavState(EMediaNavState.MEDIANAVSTATE_BEGUN);
                    }
                }
                break;

                case EMediaEvent.MEDIA_EVENT_NAVIGATE_COMPLETE:
                {
                    string url = plugin.getNavigateURI();
                    if (getNavState() == EMediaNavState.MEDIANAVSTATE_BEGUN)
                    {
                        if (mCurrentMediaURL == url)
                        {
                            // This is a navigate that takes us to the same url as the previous navigate.
                            setNavState(EMediaNavState.MEDIANAVSTATE_COMPLETE_BEFORE_LOCATION_CHANGED_SPURIOUS);
                        }
                        else
                        {
                            mCurrentMediaURL = url;
                            setNavState(EMediaNavState.MEDIANAVSTATE_COMPLETE_BEFORE_LOCATION_CHANGED);
                        }
                    }
                    else if (getNavState() == EMediaNavState.MEDIANAVSTATE_SERVER_BEGUN)
                    {
                        mCurrentMediaURL = url;
                        setNavState(EMediaNavState.MEDIANAVSTATE_SERVER_COMPLETE_BEFORE_LOCATION_CHANGED);
                    }
                    else
                    {
                        // all other cases need to leave the state alone.
                    }
                }
                break;

                case EMediaEvent.MEDIA_EVENT_LOCATION_CHANGED:
                {
                    string url = plugin.getLocation();

                    if (getNavState() == EMediaNavState.MEDIANAVSTATE_BEGUN)
                    {
                        if (mCurrentMediaURL == url)
                        {
                            // This is a navigate that takes us to the same url as the previous navigate.
                            setNavState(EMediaNavState.MEDIANAVSTATE_FIRST_LOCATION_CHANGED_SPURIOUS);
                        }
                        else
                        {
                            mCurrentMediaURL = url;
                            setNavState(EMediaNavState.MEDIANAVSTATE_FIRST_LOCATION_CHANGED);
                        }
                    }
                    else if (getNavState() == EMediaNavState.MEDIANAVSTATE_SERVER_BEGUN)
                    {
                        mCurrentMediaURL = url;
                        setNavState(EMediaNavState.MEDIANAVSTATE_SERVER_FIRST_LOCATION_CHANGED);
                    }
                    else
                    {
                        bool internal_nav = false;
                        if (url != mCurrentMediaURL)
                        {
                            // Check if it is internal navigation
                            // Note: Not sure if we should detect internal navigations as 'address change',
                            // but they are not redirects and do not cause NAVIGATE_BEGIN (also see SL-1005)
                            int pos = url.IndexOf('#');
                            if (pos >= 0)
                            {
                                // assume that new link always have '#', so this is either
                                // transfer from 'link#1' to 'link#2' or from link to 'link#2'
                                // filter out cases like 'redirect?link'
                                string base_url = url.Substring(0, pos);
                                pos = mCurrentMediaURL.IndexOf(base_url, StringComparison.Ordinal);
                                if (pos == 0)
                                {
                                    // base link hasn't changed
                                    internal_nav = true;
                                }
                            }
                        }

                        if (internal_nav)
                        {
                            // Internal navigation by '#'
                            mCurrentMediaURL = url;
                            setNavState(EMediaNavState.MEDIANAVSTATE_FIRST_LOCATION_CHANGED);
                        }
                        else
                        {
                            // Don't track redirects.
                            setNavState(EMediaNavState.MEDIANAVSTATE_NONE);
                        }
                    }
                }
                break;

                case EMediaEvent.MEDIA_EVENT_PICK_FILE_REQUEST:
                {
                    // init_threaded_picker_load_dialog(plugin, LLFilePicker::FFLOAD_ALL, plugin->getIsMultipleFilePick());
                    LLViewerMedia.RaisePickFile(mTextureId, plugin.getIsMultipleFilePick());
                }
                break;

                case EMediaEvent.MEDIA_EVENT_AUTH_REQUEST:
                {
                    // pass in host name and realm for site (may be zero length but will always exist)
                    LLURI raw_url = new LLURI(plugin.getAuthURL());
                    LLViewerMedia.RaiseAuth(mTextureId, raw_url.Authority, plugin.getAuthRealm());
                }
                break;

                case EMediaEvent.MEDIA_EVENT_CLOSE_REQUEST:
                {
                    string uuid = plugin.getClickUUID();

                    MediaLog.Info("Media", "MEDIA_EVENT_CLOSE_REQUEST for uuid " + uuid);

                    if (string.IsNullOrEmpty(uuid))
                    {
                        // This close request is directed at this instance, let it fall through.
                    }
                    else
                    {
                        // This close request is directed at another instance
                        pass_through = false;
                        LLViewerMedia.RaiseClose(uuid);
                    }
                }
                break;

                case EMediaEvent.MEDIA_EVENT_GEOMETRY_CHANGE:
                {
                    string uuid = plugin.getClickUUID();

                    MediaLog.Info("Media", "MEDIA_EVENT_GEOMETRY_CHANGE for uuid " + uuid);

                    if (string.IsNullOrEmpty(uuid))
                    {
                        // This geometry change request is directed at this instance, let it fall through.
                    }
                    else
                    {
                        // This request is directed at another instance
                        pass_through = false;
                        LLViewerMedia.RaiseGeometry(uuid, plugin.getGeometryX(), plugin.getGeometryY(), plugin.getGeometryWidth(), plugin.getGeometryHeight());
                    }
                }
                break;

                default:
                    break;
            }

            if (pass_through)
            {
                // Just chain the event to observers.
                emitEvent(plugin, ev);
            }
        }

        /// <summary>The file picker's answer (init_threaded_picker_load_dialog's callback).</summary>
        public void sendPickFileResponse(IReadOnlyList<string> files)
        {
            mMediaSource?.sendPickFileResponse(files);
        }

        // ---- LLEditMenuHandler ----
        public void undo() { if (mMediaSource != null) mMediaSource.undo(); }
        public bool canUndo() => mMediaSource != null && mMediaSource.canUndo();
        public void redo() { if (mMediaSource != null) mMediaSource.redo(); }
        public bool canRedo() => mMediaSource != null && mMediaSource.canRedo();
        public void cut() { if (mMediaSource != null) mMediaSource.cut(); }
        public bool canCut() => mMediaSource != null && mMediaSource.canCut();
        public void copy() { if (mMediaSource != null) mMediaSource.copy(); }
        public bool canCopy() => mMediaSource != null && mMediaSource.canCopy();
        public void paste() { if (mMediaSource != null) mMediaSource.paste(); }
        public bool canPaste() => mMediaSource != null && mMediaSource.canPaste();
        public void doDelete() { if (mMediaSource != null) mMediaSource.doDelete(); }
        public bool canDoDelete() => mMediaSource != null && mMediaSource.canDoDelete();
        public void selectAll() { if (mMediaSource != null) mMediaSource.selectAll(); }
        public bool canSelectAll() => mMediaSource != null && mMediaSource.canSelectAll();

        public void setUpdated(bool updated)
        {
            mIsUpdated = updated;
        }

        public bool isUpdated() => mIsUpdated;

        public void calculateInterest()
        {
            // mInterest = texture->getMaxVirtualSize();
            // CF-DEVIATION: the media texture's max virtual size is the largest on-screen area of the faces using it,
            // which only the renderer knows; the objects' pixel areas from the snapshot stand in for it.
            mInterest = 0.0f;
            foreach (MediaObject o in mObjectList)
            {
                double area = o.getPixelArea();
                if (area > mInterest) mInterest = area;
            }

            // Calculate distance from the avatar, for use in the proximity calculation.
            mProximityDistance = 0.0f;
            mProximityCamera = 0.0f;
            if (mObjectList.Count != 0)
            {
                // Just use the first object in the list.  We could go through the list and find the closest object, but this should work well enough.
                MediaObject objp = mObjectList[0];

                // The distance calculation is invalid for HUD attachments -- leave both mProximityDistance and mProximityCamera at 0 for them.
                if (!objp.isHUDAttachment())
                {
                    LLVector3d obj_global = objp.getPositionGlobal();
                    LLVector3d agent_global = MediaService.Snapshot.AgentPosGlobal;
                    LLVector3d global_delta = agent_global - obj_global;
                    mProximityDistance = global_delta.magVecSquared();  // use distance-squared because it's cheaper and sorts the same.

                    int mEarLocation = gSavedSettings.getS32("MediaSoundsEarLocation");
                    LLVector3d ear_position;
                    switch (mEarLocation)
                    {
                        case 0:
                        default:
                            ear_position = MediaService.Snapshot.CameraPosGlobal;
                            break;

                        case 1:
                            ear_position = agent_global;
                            break;
                    }
                    LLVector3d camera_delta = ear_position - obj_global;
                    mProximityCamera = camera_delta.magVec();
                }
            }

            if (mNeedsMuteCheck)
            {
                // Check all objects this instance is associated with, and those objects' owners, against the mute list
                mIsMuted = false;

                Func<LLUUID, bool> isMuted = LLViewerMedia.IsMuted;
                foreach (MediaObject obj in mObjectList)
                {
                    if (obj == null) continue;
                    if (isMuted != null && isMuted(obj.getID()))
                    {
                        mIsMuted = true;
                    }
                    // CF-PORT-NEXT(MEDIA): "Attempt to mute objects when we can tell their owners are muted"
                    // (LLSelectMgr::findObjectPermissions(obj)->getOwner() against the mute list).
                }

                mNeedsMuteCheck = false;
            }
        }

        public double getApproximateTextureInterest()
        {
            double result = 0.0f;

            if (mMediaSource != null)
            {
                result = mMediaSource.getFullWidth();
                result *= mMediaSource.getFullHeight();
            }
            else
            {
                // No media source is loaded -- all we have to go on is the texture size that has been set on the impl, if any.
                result = mMediaWidth;
                result *= mMediaHeight;
            }

            return result;
        }

        public void setUsedInUI(bool used_in_ui)
        {
            mUsedInUI = used_in_ui;

            // HACK: Force elements used in UI to load right away.
            // This fixes some issues where UI code that uses the browser instance doesn't expect it to be unloaded.
            if (mUsedInUI && (mPriority == EPriority.PRIORITY_UNLOADED))
            {
                if (getVisible())
                {
                    setPriority(EPriority.PRIORITY_NORMAL);
                }
                else
                {
                    setPriority(EPriority.PRIORITY_HIDDEN);
                }

                createMediaSource();
            }
        }

        public void setBackgroundColor(LLColor4 color)
        {
            mBackgroundColor = color;

            if (mMediaSource != null)
            {
                mMediaSource.setBackgroundColor(mBackgroundColor);
            }
        }

        public double getCPUUsage()
        {
            double result = 0.0f;

            if (mMediaSource != null)
            {
                result = mMediaSource.getCPUUsage();
            }

            return result;
        }

        public void setPriority(EPriority priority)
        {
            mPriority = priority;

            if (priority == EPriority.PRIORITY_UNLOADED)
            {
                if (mMediaSource != null)
                {
                    // Need to unload the media source

                    // First, save off previous media state
                    mPreviousMediaState = mMediaSource.getStatus();
                    mPreviousMediaTime = mMediaSource.getCurrentTime();

                    destroyMediaSource();
                }
            }

            if (mMediaSource != null)
            {
                // CF-DEVIATION: queued only on change (updateMedia sets it every frame; the host needn't hear it each time).
                if (mMediaSource.LastPriority != mPriority)
                {
                    mMediaSource.LastPriority = mPriority;
                    mMediaSource.setPriority(mPriority);
                }
            }

            // NOTE: loading (or reloading) media sources whose priority has risen above PRIORITY_UNLOADED is done in update().
        }

        public void setLowPrioritySizeLimit(int size)
        {
            if (mMediaSource != null)
            {
                mMediaSource.setLowPrioritySizeLimit(size);
            }
        }

        public void setNavState(EMediaNavState state)
        {
            mMediaNavState = state;
        }

        public void setNavigateSuspended(bool suspend)
        {
            if (mNavigateSuspended != suspend)
            {
                mNavigateSuspended = suspend;
                if (!suspend)
                {
                    // We're coming out of suspend.  If someone tried to do a navigate while suspended, do one now instead.
                    if (mNavigateSuspendedDeferred)
                    {
                        mNavigateSuspendedDeferred = false;
                        navigateInternal(false /*suspend happens periodically, don't log*/);
                    }
                }
            }
        }

        public void cancelMimeTypeProbe()
        {
            if (mMimeProbe != null)
            {
                MediaHttp.CancelProbe(mMimeProbe);
                mMimeProbe = null;
            }
        }

        public void addObject(MediaObject obj)
        {
            foreach (MediaObject o in mObjectList)
            {
                if (o == obj)
                {
                    return; //already in the list.
                }
            }

            mObjectList.Add(obj);
            mNeedsMuteCheck = true;
        }

        public void removeObject(MediaObject obj)
        {
            mObjectList.Remove(obj);
            mNeedsMuteCheck = true;

            // CF-DEVIATION: Firestorm's viewer_media_t refcount frees the impl when the last LLVOVolume lets go (and
            // nothing else holds it); the C# impl is destroyed here when no object, the UI or the parcel holds it.
            if (mObjectList.Count == 0 && !mUsedInUI && !mIsParcelMedia && !mHeldByUI)
            {
                destroy();
            }
        }

        /// <summary>A UI reference (the nearby media list, a floater) keeps the impl alive without objects.</summary>
        public bool mHeldByUI;

        public IReadOnlyList<MediaObject> getObjectList() => mObjectList;

        public MediaObject getSomeObject() => mObjectList.Count > 0 ? mObjectList[0] : null;

        public void setTextureID(LLUUID id)
        {
            if (id != mTextureId)
            {
                if (mTextureId.notNull())
                {
                    // Remove this item's entry from the map
                    LLViewerMedia.sViewerMediaTextureIDMap.Remove(mTextureId);
                }

                if (id.notNull())
                {
                    LLViewerMedia.sViewerMediaTextureIDMap[id] = this;
                }

                mTextureId = id;
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool isAutoPlayable()
        {
            return (mMediaAutoPlay &&
                    gSavedSettings.getS32("ParcelMediaAutoPlayEnable") != 0 &&
                    gSavedSettings.getBOOL("MediaTentativeAutoPlay"));
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool shouldShowBasedOnClass()
        {
            // If this is parcel media or in the UI, return true always
            if (getUsedInUI() || isParcelMedia()) return true;

            bool attached_to_another_avatar = isAttachedToAnotherAvatar();
            bool inside_parcel = isInAgentParcel();

            // If it has focus, we should show it
            // This is incorrect, and causes EXT-6750 (disabled attachment media still plays)
            //  if (hasFocus())
            //      return true;

            // If it is attached to an avatar and the pref is off, we shouldn't show it
            if (attached_to_another_avatar)
            {
                return gSavedSettings.getBOOL(LLViewerMedia.SHOW_MEDIA_ON_OTHERS_SETTING);
            }
            if (inside_parcel)
            {
                return gSavedSettings.getBOOL(LLViewerMedia.SHOW_MEDIA_WITHIN_PARCEL_SETTING);
            }
            else
            {
                return gSavedSettings.getBOOL(LLViewerMedia.SHOW_MEDIA_OUTSIDE_PARCEL_SETTING);
            }
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool isObscured()
        {
            if (getUsedInUI() || isParcelMedia() || isAttachedToHUD()) return false;

            MediaSnapshot snap = MediaService.Snapshot;
            if (snap == null || !snap.HasAgentParcel)
            {
                return false;
            }

            if (snap.AgentParcelObscureMOAP && !isInAgentParcel())
            {
                return true;
            }

            return false;
        }

        public bool isAttachedToHUD()
        {
            foreach (MediaObject o in mObjectList)
            {
                if (o.isHUDAttachment())
                {
                    return true;
                }
            }
            return false;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool isAttachedToAnotherAvatar()
        {
            bool result = false;

            foreach (MediaObject o in mObjectList)
            {
                if (isObjectAttachedToAnotherAvatar(o))
                {
                    result = true;
                    break;
                }
            }
            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        //static
        public static bool isObjectAttachedToAnotherAvatar(MediaObject obj)
        {
            // Walk up parent chain -- CF-DEVIATION: done by the library (the "object" event's on_other_avatar).
            return obj.isAttachedToAnotherAvatar();
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        public bool isInAgentParcel()
        {
            bool result = false;

            foreach (MediaObject @object in mObjectList)
            {
                if (isObjectInAgentParcel(@object))
                {
                    result = true;
                    break;
                }
            }
            return result;
        }

        //////////////////////////////////////////////////////////////////////////////////////////
        //
        // static
        public static bool isObjectInAgentParcel(MediaObject obj)
        {
            return obj.inAgentParcel();
        }

        // ---- llviewermedia.h inline accessors ----
        public IMediaPlugin getMediaPlugin() => mMediaSource;
        public string getMediaURL() => mMediaURL;
        public string getHomeURL() => mHomeURL;
        public string getMediaEntryURL() => mMediaEntryURL;
        public void setHomeURL(string home_url, string mime_type = "") { mHomeURL = home_url ?? ""; mHomeMimeType = mime_type ?? ""; }
        public string getMimeType() => mMimeType;
        public bool getVisible() => mVisible;
        public bool isVisible() => mVisible;
        public bool isMediaFailed() => mMediaSourceFailed;
        public void setMediaFailed(bool val) { mMediaSourceFailed = val; }
        public bool isMediaDisabled() => mIsDisabled;
        public bool getInNearbyMediaList() => mInNearbyMediaList;
        public void setInNearbyMediaList(bool in_list) { mInNearbyMediaList = in_list; }
        public bool isParcelMedia() => mIsParcelMedia;
        public void setIsParcelMedia(bool is_parcel_media) { mIsParcelMedia = is_parcel_media; }
        public string getLastSetCursor() => mLastSetCursor;
        public void setTarget(string target) { mTarget = target ?? ""; }
        public double getInterest() => mInterest;
        public int getProximity() => mProximity;
        public double getProximityDistance() => mProximityDistance;
        public bool getUsedInUI() => mUsedInUI;
        public EPriority getPriority() => mPriority;
        public bool isTrustedBrowser() => mTrustedBrowser;
        public void setTrustedBrowser(bool trusted) { mTrustedBrowser = trusted; }
        public EMediaNavState getNavState() => mMediaNavState;
        public bool isNavigateSuspended() => mNavigateSuspended;
        public void setSuspendUpdates(bool suspend) { mSuspendUpdates = suspend; }
    }

    /// <summary>LLURI::escapePathAndData (llcommon/lluri.cpp) and the escapes it uses.</summary>
    internal static class LLURIUtil
    {
        private const string unreserved =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" +
            "0123456789" +
            "-._~";
        private const string path =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ" +
            "abcdefghijklmnopqrstuvwxyz" +
            "0123456789" +
            "$-_.+" +
            "!*'()," +
            "{}|\\^~[]`" +
            "<>#%" +
            ";/?:@&=";

        // LLURI::escape: every byte of the (UTF-8) string not in allowed becomes %XX (upper-case hex).
        private static string escape(string str, string allowed)
        {
            var sb = new System.Text.StringBuilder(str.Length);
            foreach (byte b in System.Text.Encoding.UTF8.GetBytes(str))
            {
                if (b < 0x80 && allowed.IndexOf((char)b) >= 0) sb.Append((char)b);
                else sb.Append('%').Append(b.ToString("X2"));
            }
            return sb.ToString();
        }

        private static string escapeUriQuery(string s) => escape(s, unreserved + ":@?&$;*+=%/");
        private static string escapeUriData(string s) => escape(s, unreserved + "%");
        private static string escapeUriPath(string s) => escape(s, path);

        //static
        public static string escapePathAndData(string str)
        {
            string result = "";

            const string data_marker = "data:";
            if (str.StartsWith(data_marker, StringComparison.Ordinal))
            {
                // This is not url, but data, data part needs to be properly escaped
                // data part is separated by ',' from header. Minimal data uri is "data:,"
                // See "data URI scheme"
                int separator = str.IndexOf(',');
                if (separator >= 0)
                {
                    int header_size = separator + 1;
                    string header = str.Substring(0, header_size);
                    // base64 is url-safe
                    if (header.IndexOf("base64", StringComparison.Ordinal) >= 0)
                    {
                        // assume url-safe data
                        result = str;
                    }
                    else
                    {
                        string data = str.Substring(header_size);

                        // Notes: File can be partially pre-escaped, that's why escaping ignores '%'
                        // It somewhat limits user from displaying strings like "%20" in text
                        // but that's how viewer worked for a while and user can double-escape it

                        // Header doesn't need escaping
                        result = header + escapeUriData(data);
                    }
                }
            }
            else
            {
                // try processing it as path with query separator
                // The query component is indicated by the first question
                // mark("?") character and terminated by a number sign("#")
                int delim_pos = str.IndexOf('?');
                if (delim_pos < 0)
                {
                    // alternate separator
                    delim_pos = str.IndexOf(';');
                }

                if (delim_pos >= 0)
                {
                    int path_size = delim_pos + 1;
                    string query;
                    string fragment = "";

                    int fragment_pos = str.IndexOf('#');
                    if ((fragment_pos >= 0) && (fragment_pos > delim_pos))
                    {
                        query = str.Substring(path_size, fragment_pos - path_size);
                        fragment = str.Substring(fragment_pos);
                    }
                    else
                    {
                        query = str.Substring(path_size);
                    }

                    string path_part = str.Substring(0, path_size);

                    result = escapeUriPath(path_part) + escapeUriQuery(query) + escapeUriPath(fragment);
                }
            }

            if (result.Length == 0)
            {
                // Not a known scheme or no data part, try just escaping as Uri path
                result = escapeUriPath(str);
            }
            return result;
        }
    }
}
