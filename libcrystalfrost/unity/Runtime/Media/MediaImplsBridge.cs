// libcrystalfrost - the impl list for the native code that still reads LLViewerMedia (the Nearby Media panel,
// port/llpanelnearbymedia.cpp, through the mirror in port/seams/llviewermedia.h): every impl of LLViewerMedia's priority
// list with what that code asks of it (op media_impls, sent when it changed, at most every 100 ms), and the impl calls
// it makes coming back as "input" events with op "impl" (applied here, in order). Media worker thread only.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public static class MediaImplsBridge
    {
        private static string sLastSent;
        private static double sLastTime;

        public static void Clear() => sLastSent = null;

        public static void Publish()
        {
            double now = LLMediaDataClient.Now();
            if (now - sLastTime < 0.1) return;
            sLastTime = now;

            LLViewerMedia media = LLViewerMedia.getInstance();
            JsonValue list = JsonValue.Array();
            foreach (LLViewerMediaImpl impl in LLViewerMedia.getPriorityList())
            {
                MediaObject obj = impl.getSomeObject();
                JsonValue row = JsonValue.Object()
                    .Set("id", impl.getMediaTextureID())
                    .Set("parcel", impl.isParcelMedia())
                    .Set("proximity", impl.getProximity())
                    .Set("proximity_distance", impl.getProximityDistance())
                    .Set("interest", impl.getInterest())
                    .Set("disabled", impl.isMediaDisabled())
                    .Set("playing", impl.isMediaPlaying())
                    .Set("paused", impl.isMediaPaused())
                    .Set("time_based", impl.isMediaTimeBased())
                    .Set("has_media", impl.hasMedia())
                    .Set("volume", impl.getVolume())
                    .Set("url", impl.getMediaURL() ?? "")
                    .Set("current_url", impl.getCurrentMediaURL() ?? "")
                    .Set("home_url", impl.getHomeURL() ?? "")
                    .Set("name", impl.getName() ?? "")
                    .Set("mime_type", impl.getMimeType() ?? "")
                    .Set("used_in_ui", impl.getUsedInUI())
                    .Set("object", obj != null ? obj.getID() : LLUUID.Null)
                    .Set("hud", impl.isAttachedToHUD())
                    .Set("other_avatar", impl.isAttachedToAnotherAvatar())
                    .Set("in_agent_parcel", impl.isInAgentParcel())
                    .Set("priority", (int)impl.getPriority())
                    .Set("cpu", impl.getCPUUsage())
                    .Set("playable", impl.isPlayable())
                    .Set("forced_unloaded", impl.isForcedUnloaded())
                    .Set("has_focus", impl.hasFocus())
                    .Set("entry_url", impl.getMediaEntryURL() ?? "")
                    .Set("approx_interest", impl.getApproximateTextureInterest());
                list.Add(row);
            }
            JsonValue op = JsonValue.Object()
                .Set("op", "media_impls")
                .Set("any_showing", media.isAnyMediaShowing())
                .Set("any_playing", media.isAnyMediaPlaying())
                .Set("has_parcel_media", LLViewerMedia.hasParcelMedia())
                .Set("parcel_media_playing", LLViewerMedia.isParcelMediaPlaying());
            // the parcel media impl and URL (the native LLViewerParcelMedia mirror's getParcelMedia / getURL)
            LLViewerParcelMedia parcel_media = LLViewerParcelMedia.getInstance();
            LLViewerMediaImpl parcel_impl = parcel_media.getParcelMedia();
            op.Set("parcel_media_id", parcel_impl != null ? parcel_impl.getMediaTextureID() : LLUUID.Null)
              .Set("parcel_media_url", parcel_media.getURL() ?? "");
            op.Set("impls", list);
            string text = op.ToString();
            if (text == sLastSent) return;
            sLastSent = text;
            MediaNative.Op(op);
        }

        /// <summary>An "input" event with op "impl": {cmd, media_id, value?}.</summary>
        public static void OnCommand(JsonValue e)
        {
            string cmd = e["cmd"].AsString();
            LLViewerMedia media = LLViewerMedia.getInstance();
            switch (cmd)
            {
                case "set_all_enabled":
                    media.setAllMediaEnabled(e["value"].AsBool());
                    return;
                case "set_all_paused":
                    media.setAllMediaPaused(e["value"].AsBool());
                    return;
                // the native LLViewerParcelMedia mirror (the Nearby Media panel): the agent parcel is the C#'s own
                case "parcel_play":
                {
                    LLParcel parcel = LLViewerParcelMedia.getAgentParcel();
                    if (parcel != null) LLViewerParcelMedia.getInstance().play(parcel);
                    return;
                }
                case "parcel_filter":
                {
                    LLParcel parcel = LLViewerParcelMedia.getAgentParcel();
                    if (parcel != null) LLViewerParcelMedia.getInstance().filterMediaUrl(parcel);
                    return;
                }
                case "parcel_stop":
                    LLViewerParcelMedia.getInstance().stop();
                    return;
                case "parcel_pause":
                    LLViewerParcelMedia.getInstance().pause();
                    return;
            }
            LLViewerMediaImpl impl = LLViewerMedia.getMediaImplFromTextureID(e["media_id"].AsUUID());
            if (impl == null) return;
            switch (cmd)
            {
                case "set_disabled": impl.setDisabled(e["value"].AsBool(), e.Has("force_play") && e["force_play"].AsBool()); break;
                case "play": impl.play(); break;
                case "stop": impl.stop(); break;
                case "pause": impl.pause(); break;
                case "start": impl.start(); break;
                case "set_volume": impl.setVolume((float)e["value"].AsDouble()); break;
                case "set_mute": impl.setMute(e["value"].AsBool()); break;
                case "navigate_home": impl.navigateHome(); break;
                case "focus_zoom":
                {
                    // LLViewerMediaFocus::focusZoomOnMedia: the impl's first object and the face it is on
                    MediaObject obj = impl.getSomeObject();
                    if (obj == null) break;
                    int face = obj.getFaceIndexWithMediaImpl(impl, -1);
                    MediaNative.Op(JsonValue.Object().Set("op", "focus_zoom").Set("media_id", impl.getMediaTextureID())
                        .Set("object", obj.getID()).Set("face", face));
                    break;
                }
            }
        }
    }
}
