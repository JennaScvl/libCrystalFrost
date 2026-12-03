// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Manip;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public static class MediaFocusInput
    {
        public static event Action<LLUUID, int, LLUUID, bool> ControlsFaceChanged;

        private static readonly Dictionary<LLUUID, string> sSent = new Dictionary<LLUUID, string>();

        public static void Clear() => sSent.Clear();

        public static void OnInputEvent(JsonValue e)
        {
            string op = e["op"].AsString();
            LLUUID media_id = e.Has("media_id") ? e["media_id"].AsUUID() : LLUUID.Null;
            LLViewerMediaImpl impl = media_id.notNull() ? LLViewerMedia.getMediaImplFromTextureID(media_id) : null;
            uint mask = e.Has("mask") ? (uint)e["mask"].AsInt() : 0u;

            switch (op)
            {
                case "focus_face":
                    LLViewerMediaFocus.setFocusedObjectID(e["object"].AsUUID());
                    if (impl != null)
                    {
                        impl.setDisabled(false);
                        if (e.Has("navigate"))
                        {
                            impl.navigateTo(e["navigate"].AsString(), "", true);
                        }
                        impl.focus(true);
                    }
                    break;
                case "focus_object":
                    LLViewerMediaFocus.setFocusedObjectID(e["object"].AsUUID());
                    break;
                case "focus":
                    impl?.focus(e["focus"].AsBool());
                    break;
                case "mouse_down":
                    impl?.mouseDown(UV(e), mask);
                    break;
                case "mouse_move":
                    impl?.mouseMove(UV(e), mask);
                    break;
                case "double_click":
                    impl?.mouseDoubleClick(UV(e), mask);
                    break;
                case "capture_lost":
                    impl?.onMouseCaptureLost();
                    break;
                case "scroll":
                    impl?.scrollWheel(UV(e), e["x"].AsInt(), e["y"].AsInt(), mask);
                    break;
                case "key_down":
                    impl?.handleKeyHere(e["key"].AsInt(), mask, null);
                    break;
                case "key_up":
                    impl?.handleKeyUpHere(e["key"].AsInt(), mask, null);
                    break;
                case "char":
                    impl?.handleUnicodeCharHere(e["char"].AsInt(), mask, null);
                    break;
                case "impl":
                    MediaImplsBridge.OnCommand(e);
                    break;
                case "controls":
                    ControlsFaceChanged?.Invoke(e["object"].AsUUID(), e["face"].AsInt(), media_id, e["focused"].AsBool());
                    break;
                case "controls_shape":
                    LLPanelPrimMediaControls.OnShapeEvent(e);
                    break;
            }
        }

        private static LLVector2 UV(JsonValue e)
        {
            JsonValue uv = e["uv"];
            return uv != null && uv.IsArray && uv.Count >= 2
                ? new LLVector2((float)uv[0].AsDouble(), (float)uv[1].AsDouble())
                : new LLVector2(0f, 0f);
        }

        public static void PublishFaceTable()
        {
            MediaImplsBridge.Publish();
            LLPanelPrimMediaControls.Tick();

            var seen = new HashSet<LLUUID>();
            foreach (MediaObject obj in MediaObjects.All)
            {
                if (obj.isDead()) continue;
                LLUUID id = obj.getID();
                seen.Add(id);
                JsonValue faces = JsonValue.Array();
                int count = obj.getNumTEs();
                for (int face = 0; face < count; face++)
                {
                    LLMediaEntry mep = obj.getTEMediaData(face);
                    if (mep == null) continue;
                    LLViewerMediaImpl impl = LLViewerMedia.getMediaImplFromTextureID(mep.MediaID);
                    JsonValue row = JsonValue.Object()
                        .Set("face", face)
                        .Set("media_id", mep.MediaID)
                        .Set("auto_zoom", mep.AutoZoom)
                        .Set("first_click_interact", mep.FirstClickInteract)
                        .Set("has_impl", impl != null)
                        .Set("impl_has_media", impl != null && impl.hasMedia())
                        .Set("current_url", mep.CurrentURL)
                        .Set("home_url", mep.HomeURL);
                    faces.Add(row);
                }
                string text = faces.ToString();
                if (sSent.TryGetValue(id, out string last) && last == text) continue;
                sSent[id] = text;
                MediaNative.Op(JsonValue.Object().Set("op", "media_faces").Set("id", id).Set("faces", faces));
            }

            if (sSent.Count > seen.Count)
            {
                var gone = new List<LLUUID>();
                foreach (LLUUID id in sSent.Keys)
                    if (!seen.Contains(id)) gone.Add(id);
                foreach (LLUUID id in gone) sSent.Remove(id);
            }
        }
    }
}
