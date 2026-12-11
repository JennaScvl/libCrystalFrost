// libcrystalfrost - the media half of newview/llvovolume.cpp in C# (LLVOVolume::hasMedia .. getFaceIndexWithMediaImpl,
// LLMediaDataClientObjectImpl, initClass/cleanupClass's media data clients), plus the media part of
// llprimitive/lltextureentry.cpp (the per-TE media flag and LLMediaEntry, the media version string helpers).
//
// CF-DEVIATION: the LLVOVolume itself lives in the library. The bridge forwards what processUpdateMessage decided
// ("object" events: the per-TE media flags, the media version string, the request to make) and markDead ("dead"); the
// object's live state the media code reads (pixel area, global position, selection, agent parcel) comes from the bridge
// snapshot. The TE media data (LLTextureEntry::mMediaEntry) is kept here, one LLMediaEntry per face.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>LLTextureEntry's media version string helpers (lltextureentry.cpp).</summary>
    public static class LLTextureEntryMedia
    {
        private const string MEDIA_VERSION_STRING_PREFIX = "x-mv:";

        //static
        public static uint getVersionFromMediaVersionString(string version_string)
        {
            uint version = 0;
            if (!string.IsNullOrEmpty(version_string))
            {
                int found = version_string.IndexOf(MEDIA_VERSION_STRING_PREFIX, StringComparison.Ordinal);
                if (found >= 0)
                {
                    found = version_string.IndexOf('/', found);
                    // std::string::substr(pos, count): count is the '/' position (Firestorm's quirk), clamped
                    int start = MEDIA_VERSION_STRING_PREFIX.Length;
                    int count = found < 0 ? version_string.Length - start : Math.Min(found, version_string.Length - start);
                    string v = start <= version_string.Length ? version_string.Substring(start, Math.Max(0, count)) : "";
                    version = strtoul(v);
                }
            }
            return version;
        }

        //static
        public static LLUUID getAgentIDFromMediaVersionString(string version_string)
        {
            LLUUID id = LLUUID.Null;
            if (!string.IsNullOrEmpty(version_string))
            {
                int found = version_string.IndexOf(MEDIA_VERSION_STRING_PREFIX, StringComparison.Ordinal);
                if (found >= 0)
                {
                    found = version_string.IndexOf('/', found);
                    if (found >= 0)
                    {
                        string v = version_string.Substring(found + 1);
                        LLUUID.TryParse(v, out id);
                    }
                }
            }
            return id;
        }

        //static
        public static bool isMediaVersionString(string version_string) =>
            version_string != null && version_string.IndexOf(MEDIA_VERSION_STRING_PREFIX, StringComparison.Ordinal) >= 0;

        // strtoul(v, NULL, 10): leading whitespace, optional sign, digits; stops at the first non-digit.
        private static uint strtoul(string s)
        {
            int i = 0;
            while (i < s.Length && char.IsWhiteSpace(s[i])) i++;
            bool neg = false;
            if (i < s.Length && (s[i] == '+' || s[i] == '-')) { neg = s[i] == '-'; i++; }
            ulong v = 0;
            while (i < s.Length && s[i] >= '0' && s[i] <= '9')
            {
                v = v * 10 + (ulong)(s[i] - '0');
                if (v > uint.MaxValue) { v = uint.MaxValue; break; }
                i++;
            }
            uint r = (uint)v;
            return neg ? unchecked((uint)-(int)r) : r;
        }
    }

    /// <summary>LLMediaDataClientObjectImpl: one per request, wrapping the object (llvovolume.cpp).</summary>
    internal sealed class LLMediaDataClientObjectImpl : IMediaDataClientObject
    {
        private readonly MediaObject mObject;
        private readonly bool mNew;

        public LLMediaDataClientObjectImpl(MediaObject obj, bool isNew)
        {
            mObject = obj;
            mNew = isNew;
            mObject.addMDCImpl();
        }

        // CF-DEVIATION: ~LLMediaDataClientObjectImpl's removeMDCImpl has no destructor to run in C#; the count is
        // informational only (Firestorm reads it nowhere in the media path).

        public byte GetMediaDataCount() => mObject.getNumTEs();

        public JsonValue GetMediaDataLLSD(byte index)
        {
            JsonValue result = JsonValue.Null();
            LLMediaEntry media = mObject.getTEMediaData(index);
            if (media != null)
            {
                result = media.AsLLSD();
                // XXX HACK: workaround bug in asLLSD() where whitelist is not set properly
                // See DEV-41949
                if (!result.Has(LLMediaEntry.WHITELIST_KEY) || result[LLMediaEntry.WHITELIST_KEY].IsNull)
                {
                    result.Set(LLMediaEntry.WHITELIST_KEY, JsonValue.Array());
                }
            }
            return result;
        }

        public bool IsCurrentMediaUrl(byte index, string url)
        {
            if (index < mObject.getNumTEs())
            {
                LLMediaEntry media = mObject.getTEMediaData(index);
                if (media != null)
                {
                    return media.CurrentURL == url;
                }
            }
            return string.IsNullOrEmpty(url);
        }

        public LLUUID GetID() => mObject.getID();

        public void MediaNavigateBounceBack(byte index) => mObject.mediaNavigateBounceBack(index);

        public bool HasMedia() => mObject.hasMedia();

        public void UpdateObjectMediaData(JsonValue data, string versionString) =>
            mObject.updateObjectMediaData(data, versionString);

        public double GetMediaInterest()
        {
            double interest = mObject.getTotalMediaInterest();
            if (interest < 0.0)
            {
                // media interest not valid yet, try pixel area
                interest = mObject.getPixelArea();
                // HACK: force recalculation of pixel area if interest is the "magic default" of 1024.
                // CF-DEVIATION: setPixelAreaAndAngle runs in the library each frame; the snapshot value is current.
            }
            return interest;
        }

        public bool IsInterestingEnough() => LLViewerMedia.getInstance().isInterestingEnough(mObject, GetMediaInterest());

        public string GetCapabilityUrl(string name) => mObject.getCapability(name);

        public bool IsDead() => mObject.isDead();

        public uint GetMediaVersion() => LLTextureEntryMedia.getVersionFromMediaVersionString(mObject.getMediaURL());

        public bool IsNew() => mNew;
    }

    /// <summary>
    /// The media half of one LLVOVolume (one per object id the bridge reported). Media thread only.
    /// </summary>
    public sealed class MediaObject
    {
        public enum MediaPermType
        {
            MEDIA_PERM_INTERACT,
            MEDIA_PERM_CONTROL
        }

        // LLTextureEntry's media part: the MF_HAS_MEDIA flag and mMediaEntry
        private sealed class TEMedia
        {
            public bool HasMedia;
            public LLMediaEntry Entry;
        }

        private readonly LLUUID mID;
        private readonly List<TEMedia> mTEs = new List<TEMedia>();
        private readonly List<LLViewerMediaImpl> mMediaImplList = new List<LLViewerMediaImpl>();
        private long mLastFetchedMediaVersion = -1;
        private int mMDCImplCount;
        private bool mDead;

        // what the bridge's "object" event says
        private string mRegion = "";
        private string mMediaURL = "";  // mMedia->mMediaURL: the media version string
        private bool mIsAttachment;
        private bool mIsHUDAttachment;
        private bool mOnOtherAvatar;
        private bool mOwnerYou;

        internal MediaObject(LLUUID id)
        {
            mID = id;
        }

        public LLUUID getID() => mID;
        public bool isDead() => mDead;
        public byte getNumTEs() => (byte)Math.Min(mTEs.Count, 255);
        public string getMediaURL() => mMediaURL;
        public bool isAttachment() => mIsAttachment;
        public bool isHUDAttachment() => mIsHUDAttachment;
        /// <summary>LLViewerMediaImpl::isObjectAttachedToAnotherAvatar (the parent walk is done in the library).</summary>
        public bool isAttachedToAnotherAvatar() => mOnOtherAvatar;
        public bool permYouOwner() => mOwnerYou;
        public void addMDCImpl() => mMDCImplCount++;
        public void removeMDCImpl() => mMDCImplCount--;

        // ---- the snapshot's view of the LLVOVolume ----
        private JsonValue Snap => MediaService.Snapshot != null ? MediaService.Snapshot.Object(mID) : JsonValue.Undefined;

        public double getPixelArea() => Snap["pixel_area"].AsDouble();
        public LLVector3d getPositionGlobal() => Snap["pos_global"].AsVec3d();
        /// <summary>LLViewerParcelMgr::inAgentParcel(getPositionGlobal()).</summary>
        public bool inAgentParcel() => Snap["in_agent_parcel"].AsBool();
        /// <summary>LLSelectMgr::getSelection()->contains(this).</summary>
        public bool isSelected() => Snap["selected"].AsBool();
        /// <summary>
        /// LLSelectMgr::findObjectPermissions(this) && gAgent.isInGroup(perm->getGroup()): Firestorm only has the
        /// permissions (and so the group) of selected objects.
        /// </summary>
        public bool isInGroupIfSelected() => Snap["in_group_if_selected"].AsBool();

        public string getCapability(string name) =>
            MediaService.Snapshot != null ? MediaService.Snapshot.GetCapability(mRegion, name) : "";

        public LLMediaEntry getTEMediaData(int index) =>
            index >= 0 && index < mTEs.Count ? mTEs[index].Entry : null;

        /// <summary>LLTextureEntry::hasMedia of a face (getTE(face) && te->hasMedia()).</summary>
        public bool teHasMedia(int index) => index >= 0 && index < mTEs.Count && mTEs[index].HasMedia;

        /// <summary>LLTextureEntry::mergeIntoMediaData of a face (getTE(face)->mergeIntoMediaData).</summary>
        public void mergeIntoTEMediaData(int index, JsonValue media_fields)
        {
            if (index >= 0 && index < mTEs.Count)
            {
                mergeIntoTEMediaData(mTEs[index], media_fields);
            }
        }

        // LLTextureEntry::setMediaFlags (the "special code for media handling")
        private void setTEMediaFlag(int index, bool has_media)
        {
            TEMedia te = mTEs[index];
            if (te.HasMedia != has_media)
            {
                te.HasMedia = has_media;
                if (te.HasMedia && te.Entry == null)
                {
                    te.Entry = new LLMediaEntry();
                }
                else if (!te.HasMedia && te.Entry != null)
                {
                    te.Entry = null;
                }
            }
        }

        // LLTextureEntry::updateMediaData
        private bool updateTEMediaData(TEMedia te, JsonValue media_data)
        {
            if (media_data == null || media_data.IsNull)
            {
                // clear the media data
                te.HasMedia = false;
                te.Entry = null;
                return false;
            }
            else
            {
                te.HasMedia = true;
                if (te.Entry == null)
                {
                    te.Entry = new LLMediaEntry();
                }
                // *NOTE: this will *clobber* all of the fields in mMediaEntry
                // with whatever fields are present (or not present) in media_data!
                te.Entry.FromLLSD(media_data);
                return true;
            }
        }

        // LLTextureEntry::mergeIntoMediaData
        private void mergeIntoTEMediaData(TEMedia te, JsonValue media_fields)
        {
            te.HasMedia = true;
            if (te.Entry == null)
            {
                te.Entry = new LLMediaEntry();
            }
            // *NOTE: this will *merge* the data in media_fields
            // with the data in our media entry
            te.Entry.MergeFromLLSD(media_fields);
        }

        /// <summary>The media block at the end of LLVOVolume::processUpdateMessage (the bridge's "object" event).</summary>
        internal void processUpdateMessage(JsonValue ev)
        {
            mRegion = ev["region"].AsString() ?? "";
            mMediaURL = ev["url"].AsString() ?? "";
            mIsAttachment = ev["attachment"].AsBool();
            mIsHUDAttachment = ev["hud"].AsBool();
            mOnOtherAvatar = ev["on_other_avatar"].AsBool();
            mOwnerYou = ev["owner_you"].AsBool();

            // the TE unpack: the TE count and each TE's media flag
            int te_count = Math.Max(0, ev["te_count"].AsInt());
            while (mTEs.Count < te_count) mTEs.Add(new TEMedia());
            if (mTEs.Count > te_count) mTEs.RemoveRange(te_count, mTEs.Count - te_count);
            if (mMediaImplList.Count < te_count)
            {
                // mMediaImplList.resize(getNumTEs()) (LLVOVolume::setNumTEs)
                while (mMediaImplList.Count < te_count) mMediaImplList.Add(null);
            }
            JsonValue flags = ev["media"];
            for (int i = 0; i < te_count; i++)
            {
                setTEMediaFlag(i, flags[i].AsInt() != 0);
            }

            switch (ev["request"].AsString())
            {
                case "fetch":
                    requestMediaDataUpdate(false);
                    break;
                case "fetch_new":
                    requestMediaDataUpdate(true);
                    break;
            }
            // ...and clean up any media impls
            cleanUpMediaImpls();
        }

        /// <summary>LLVOVolume::markDead's media part.</summary>
        internal void markDead()
        {
            if (mDead) return;
            // CF-DEVIATION: the count never drops (no destructor), so this means "ever had a request made".
            if (mMDCImplCount > 0)
            {
                IMediaDataClientObject obj = new LLMediaDataClientObjectImpl(this, false);
                if (MediaObjects.sObjectMediaClient != null) MediaObjects.sObjectMediaClient.RemoveFromQueue(obj);
                if (MediaObjects.sObjectMediaNavigateClient != null) MediaObjects.sObjectMediaNavigateClient.RemoveFromQueue(obj);
            }

            // Detach all media impls from this object
            for (int face = 0; face < mMediaImplList.Count; face++)
            {
                removeMediaImpl(face);
            }
            mDead = true;
        }

        public bool hasMedia()
        {
            bool result = false;
            int numTEs = getNumTEs();
            for (int i = 0; i < numTEs; i++)
            {
                if (mTEs[i].HasMedia)
                {
                    result = true;
                    break;
                }
            }
            return result;
        }

        public void requestMediaDataUpdate(bool isNew)
        {
            if (MediaObjects.sObjectMediaClient != null)
                MediaObjects.sObjectMediaClient.FetchMedia(new LLMediaDataClientObjectImpl(this, isNew));
        }

        public bool isMediaDataBeingFetched() =>
            MediaObjects.sObjectMediaClient != null &&
            MediaObjects.sObjectMediaClient.IsInQueue(new LLMediaDataClientObjectImpl(this, false));

        public void cleanUpMediaImpls()
        {
            // Iterate through our TEs and remove any Impls that are no longer used
            int numTEs = getNumTEs();
            for (int i = 0; i < numTEs; i++)
            {
                if (!mTEs[i].HasMedia)
                {
                    // Delete the media IMPL!
                    removeMediaImpl(i);
                }
            }
        }

        public void updateObjectMediaData(JsonValue media_data_array, string media_version)
        {
            // media_data_array is an array of media entry maps
            // media_version is the version string in the response.
            uint fetched_version = LLTextureEntryMedia.getVersionFromMediaVersionString(media_version);

            // Only update it if it is newer!
            if ((int)fetched_version > mLastFetchedMediaVersion)
            {
                mLastFetchedMediaVersion = (int)fetched_version;

                int texture_index = 0;
                foreach (JsonValue item in media_data_array.Items)
                {
                    syncMediaData(texture_index, item, false/*merge*/, false/*ignore_agent*/);
                    ++texture_index;
                }
            }
        }

        public void syncMediaData(int texture_index, JsonValue media_data, bool merge, bool ignore_agent)
        {
            if (mDead)
            {
                // If the object has been marked dead, don't process media updates.
                return;
            }

            if (texture_index < 0 || texture_index >= mTEs.Count)
            {
                return;
            }
            TEMedia te = mTEs[texture_index];

            string previous_url = "";
            LLMediaEntry mep = te.Entry;
            if (mep != null)
            {
                // Save the "current url" from before the update so we can tell if
                // it changes.
                previous_url = mep.CurrentURL;
            }

            if (merge)
            {
                mergeIntoTEMediaData(te, media_data);
            }
            else
            {
                // XXX Question: what if the media data is undefined LLSD, but the
                // update we got above said that we have media flags??  Here we clobber
                // that, assuming the data from the service is more up-to-date.
                updateTEMediaData(te, media_data);
            }

            mep = te.Entry;
            if (mep != null)
            {
                bool update_from_self = false;
                if (!ignore_agent)
                {
                    LLUUID updating_agent = LLTextureEntryMedia.getAgentIDFromMediaVersionString(getMediaURL());
                    update_from_self = (updating_agent == MediaService.Snapshot.AgentId);
                }
                LLViewerMediaImpl media_impl = LLViewerMedia.getInstance().updateMediaImpl(mep, previous_url, update_from_self);

                bool media_autoplay_huds = MediaService.gSavedSettings.getBOOL("MediaAutoPlayHuds");
                bool was_loaded = media_impl.hasMedia();
                if (isHUDAttachment() && media_autoplay_huds && !was_loaded)
                {
                    string url = mep.CurrentURL;
                    if (media_impl.getCurrentMediaURL() != url)
                    {
                        media_impl.navigateTo(url, "", false, true);
                    }
                }

                addMediaImpl(media_impl, texture_index);
            }
            else
            {
                removeMediaImpl(texture_index);
            }
        }

        public void mediaNavigateBounceBack(byte texture_index)
        {
            // Find the media entry for this navigate
            LLMediaEntry mep = getTEMediaData(texture_index);
            LLViewerMediaImpl impl = getMediaImpl(texture_index);

            if (mep != null && impl != null)
            {
                string url = mep.CurrentURL;
                // Look for a ":", if not there, assume "https://"
                if (!string.IsNullOrEmpty(url) && url.IndexOf(':') < 0)
                {
                    url = "https://" + url;
                }
                // If the url we're trying to "bounce back" to is either empty or not
                // allowed by the whitelist, try the home url.  If *that* doesn't work,
                // set the media as failed and unload it
                if (string.IsNullOrEmpty(url) || !mep.CheckCandidateUrl(url))
                {
                    url = mep.HomeURL;
                    // Look for a ":", if not there, assume "https://"
                    if (!string.IsNullOrEmpty(url) && url.IndexOf(':') < 0)
                    {
                        url = "https://" + url;
                    }
                }
                if (string.IsNullOrEmpty(url) || !mep.CheckCandidateUrl(url))
                {
                    // The url to navigate back to is not good, and we have nowhere else
                    // to go.
                    MediaLog.Warn("MediaOnAPrim", "FAILED to bounce back URL \"" + url + "\" -- unloading impl");
                    impl.setMediaFailed(true);
                }
                // Make sure we are not bouncing to url we came from
                else if (impl.getCurrentMediaURL() != url)
                {
                    // Okay, navigate now
                    MediaLog.Info("MediaOnAPrim", "bouncing back to URL: " + url);
                    impl.navigateTo(url, "", false, true);
                }
            }
        }

        public bool hasMediaPermission(LLMediaEntry media_entry, MediaPermType perm_type)
        {
            // NOTE: This logic ALMOST duplicates the logic in the server (in particular, in llmediaservice.cpp).
            if (null == media_entry) return false; // XXX should we assert here?

            // The agent has permissions if:
            // - world permissions are on, or
            // - group permissions are on, and agent_id is in the group, or
            // - agent permissions are on, and agent_id is the owner

            // *NOTE: We *used* to check for modify permissions here (i.e. permissions were
            // granted if permModify() was true).  However, this doesn't make sense in the
            // viewer: we don't want to show controls or allow interaction if the author
            // has deemed it so.  See DEV-42115.

            byte media_perms = (perm_type == MediaPermType.MEDIA_PERM_INTERACT) ? media_entry.PermsInteract : media_entry.PermsControl;

            // World permissions
            if (0 != (media_perms & LLMediaEntry.PERM_ANYONE))
            {
                return true;
            }

            // Group permissions
            else if (0 != (media_perms & LLMediaEntry.PERM_GROUP))
            {
                if (isInGroupIfSelected())
                {
                    return true;
                }
            }

            // Owner permissions
            else if (0 != (media_perms & LLMediaEntry.PERM_OWNER) && permYouOwner())
            {
                return true;
            }

            return false;
        }

        public void mediaNavigated(LLViewerMediaImpl impl, IMediaPlugin plugin, string new_location)
        {
            bool block_navigation = false;
            // FIXME: if/when we allow the same media impl to be used by multiple faces, the logic here will need to be fixed
            // to deal with multiple face indices.
            int face_index = getFaceIndexWithMediaImpl(impl, -1);

            // Find the media entry for this navigate
            LLMediaEntry mep = getTEMediaData(face_index);

            if (mep != null)
            {
                if (!mep.CheckCandidateUrl(new_location))
                {
                    block_navigation = true;
                }
                if (!block_navigation && !hasMediaPermission(mep, MediaPermType.MEDIA_PERM_INTERACT))
                {
                    block_navigation = true;
                }
            }
            else
            {
                MediaLog.Warn("MediaOnAPrim", "Couldn't find media entry!");
            }

            if (block_navigation)
            {
                MediaLog.Info("MediaOnAPrim", "blocking navigate to URI " + new_location);

                // "bounce back" to the current URL from the media entry
                mediaNavigateBounceBack((byte)face_index);
            }
            else if (MediaObjects.sObjectMediaNavigateClient != null)
            {
                MediaObjects.sObjectMediaNavigateClient.Navigate(new LLMediaDataClientObjectImpl(this, false), (byte)face_index, new_location);
            }
        }

        public void mediaEvent(LLViewerMediaImpl impl, IMediaPlugin plugin, EMediaEvent ev)
        {
            switch (ev)
            {
                case EMediaEvent.MEDIA_EVENT_LOCATION_CHANGED:
                {
                    switch (impl.getNavState())
                    {
                        case LLViewerMediaImpl.EMediaNavState.MEDIANAVSTATE_FIRST_LOCATION_CHANGED:
                        {
                            // This is the first location changed event after the start of a non-server-directed nav.  It may need to be broadcast or bounced back.
                            mediaNavigated(impl, plugin, plugin.getLocation());
                        }
                        break;

                        case LLViewerMediaImpl.EMediaNavState.MEDIANAVSTATE_FIRST_LOCATION_CHANGED_SPURIOUS:
                            // This navigate didn't change the current URL.
                            break;

                        case LLViewerMediaImpl.EMediaNavState.MEDIANAVSTATE_SERVER_FIRST_LOCATION_CHANGED:
                            // This is the first location changed event after the start of a server-directed nav.  Don't broadcast it.
                            MediaLog.Info("MediaOnAPrim", "   NOT broadcasting navigate (server-directed)");
                            break;

                        default:
                            // This is a subsequent location-changed due to a redirect.  Don't broadcast.
                            MediaLog.Info("MediaOnAPrim", "   NOT broadcasting navigate (redirect)");
                            break;
                    }
                }
                break;

                case EMediaEvent.MEDIA_EVENT_NAVIGATE_COMPLETE:
                {
                    switch (impl.getNavState())
                    {
                        case LLViewerMediaImpl.EMediaNavState.MEDIANAVSTATE_COMPLETE_BEFORE_LOCATION_CHANGED:
                        {
                            // This is the first location changed event after the start of a non-server-directed nav.  It may need to be broadcast or bounced back.
                            mediaNavigated(impl, plugin, plugin.getNavigateURI());
                        }
                        break;

                        case LLViewerMediaImpl.EMediaNavState.MEDIANAVSTATE_COMPLETE_BEFORE_LOCATION_CHANGED_SPURIOUS:
                            // This navigate didn't change the current URL.
                            break;

                        case LLViewerMediaImpl.EMediaNavState.MEDIANAVSTATE_SERVER_COMPLETE_BEFORE_LOCATION_CHANGED:
                            // This is the the navigate complete event from a server-directed nav.  Don't broadcast it.
                            MediaLog.Info("MediaOnAPrim", "   NOT broadcasting navigate (server-directed)");
                            break;

                        default:
                            // For all other states, the navigate should have been handled by LOCATION_CHANGED events already.
                            break;
                    }
                }
                break;

                case EMediaEvent.MEDIA_EVENT_FILE_DOWNLOAD:
                {
                    // Media might be blocked, waiting for a file,
                    // send an empty response to unblock it
                    plugin.sendPickFileResponse(Array.Empty<string>());

                    LLViewerMedia.RaiseNotification("MediaFileDownloadUnsupported", JsonValue.Object());
                }
                break;

                default:
                    break;
            }
        }

        public void sendMediaDataUpdate()
        {
            if (MediaObjects.sObjectMediaClient != null)
                MediaObjects.sObjectMediaClient.UpdateMedia(new LLMediaDataClientObjectImpl(this, false));
        }

        public void removeMediaImpl(int texture_index)
        {
            if (mMediaImplList.Count <= texture_index || texture_index < 0 || mMediaImplList[texture_index] == null)
            {
                return;
            }

            //make the face referencing to mMediaImplList[texture_index] to point back to the old texture.
            // CF-DEVIATION: the drawable's faces live in Unity; IFaceMediaSink does removeMediaFromFace there.
            MediaPlugins.FaceSink.ClearFaceMedia(mID, texture_index, mMediaImplList[texture_index].getMediaTextureID());

            //check if some other face(s) of this object reference(s)to this media impl.
            int i;
            int end = mMediaImplList.Count;
            for (i = 0; i < end; i++)
            {
                if (i != texture_index && mMediaImplList[i] == mMediaImplList[texture_index])
                {
                    break;
                }
            }

            if (i == end) //this object does not need this media impl.
            {
                mMediaImplList[texture_index].removeObject(this);
            }

            mMediaImplList[texture_index] = null;
        }

        public void addMediaImpl(LLViewerMediaImpl media_impl, int texture_index)
        {
            while (mMediaImplList.Count < texture_index + 1)
            {
                mMediaImplList.Add(null);
            }

            if (mMediaImplList[texture_index] != null)
            {
                if (mMediaImplList[texture_index] == media_impl)
                {
                    return;
                }

                removeMediaImpl(texture_index);
            }

            mMediaImplList[texture_index] = media_impl;
            media_impl.addObject(this);

            //add the face to show the media if it is in playing
            // CF-DEVIATION: always handed to IFaceMediaSink (Unity binds the face when it exists, or later), so the
            // "face is not available now" branch's setUpdated(true) is not needed.
            MediaPlugins.FaceSink.SetFaceMedia(mID, texture_index, media_impl.getMediaTextureID());
        }

        public LLViewerMediaImpl getMediaImpl(int face_id)
        {
            if (face_id >= 0 && mMediaImplList.Count > face_id)
            {
                return mMediaImplList[face_id];
            }
            return null;
        }

        public double getTotalMediaInterest()
        {
            // If this object is currently focused, this object has "high" interest
            if (LLViewerMediaFocus.getFocusedObjectID() == getID())
                return double.MaxValue;

            double interest = -1.0;  // means not interested;

            // If this object is selected, this object has "high" interest, but since
            // there can be more than one, we still add in calculated impl interest
            if (isSelected())
                interest = double.MaxValue / 2.0;

            int end = getNumTEs();
            for (int i = 0; i < end; ++i)
            {
                LLViewerMediaImpl impl = getMediaImpl(i);
                if (impl != null)
                {
                    if (interest == -1.0) interest = 0.0;
                    interest += impl.getInterest();
                }
            }
            return interest;
        }

        public int getFaceIndexWithMediaImpl(LLViewerMediaImpl media_impl, int start_face_id)
        {
            int end = mMediaImplList.Count;
            for (int face_id = start_face_id + 1; face_id < end; face_id++)
            {
                if (mMediaImplList[face_id] == media_impl)
                {
                    return face_id;
                }
            }
            return -1;
        }

        /// <summary>The faces whose TE has media data (for the UI: LLMediaEntry per face).</summary>
        public LLMediaEntry getMediaEntry(int face) => getTEMediaData(face);
    }

    /// <summary>The MediaObjects by id, and LLVOVolume's static media data clients. Media thread only.</summary>
    public static class MediaObjects
    {
        public static LLObjectMediaDataClient sObjectMediaClient;
        public static LLObjectMediaNavigateClient sObjectMediaNavigateClient;

        private static readonly Dictionary<LLUUID, MediaObject> sObjects = new Dictionary<LLUUID, MediaObject>();

        // static
        public static void initClass()
        {
            MediaSettings gSavedSettings = MediaService.gSavedSettings;
            // gSavedSettings better be around
            if (gSavedSettings.getBOOL("PrimMediaMasterEnabled"))
            {
                float queue_timer_delay = gSavedSettings.getF32("PrimMediaRequestQueueDelay");
                float retry_timer_delay = gSavedSettings.getF32("PrimMediaRetryTimerDelay");
                uint max_retries = gSavedSettings.getU32("PrimMediaMaxRetries");
                uint max_sorted_queue_size = gSavedSettings.getU32("PrimMediaMaxSortedQueueSize");
                uint max_round_robin_queue_size = gSavedSettings.getU32("PrimMediaMaxRoundRobinQueueSize");
                sObjectMediaClient = new LLObjectMediaDataClient(queue_timer_delay, retry_timer_delay, max_retries,
                                                                 max_sorted_queue_size, max_round_robin_queue_size);
                sObjectMediaNavigateClient = new LLObjectMediaNavigateClient(queue_timer_delay, retry_timer_delay,
                                                                             max_retries, max_sorted_queue_size, max_round_robin_queue_size);
            }
        }

        // static
        public static void cleanupClass()
        {
            foreach (MediaObject o in sObjects.Values) o.markDead();
            sObjects.Clear();
            sObjectMediaClient = null;
            sObjectMediaNavigateClient = null;
        }

        public static MediaObject Find(LLUUID id) => sObjects.TryGetValue(id, out MediaObject o) ? o : null;

        public static IEnumerable<MediaObject> All => sObjects.Values;

        internal static void OnObjectEvent(JsonValue ev)
        {
            LLUUID id = ev["id"].AsUUID();
            if (id.isNull()) return;
            if (!sObjects.TryGetValue(id, out MediaObject obj) || obj.isDead())
            {
                obj = new MediaObject(id);
                sObjects[id] = obj;
            }
            obj.processUpdateMessage(ev);
        }

        internal static void OnDeadEvent(LLUUID id)
        {
            if (!sObjects.TryGetValue(id, out MediaObject obj)) return;
            obj.markDead();
            sObjects.Remove(id);
        }
    }
}
