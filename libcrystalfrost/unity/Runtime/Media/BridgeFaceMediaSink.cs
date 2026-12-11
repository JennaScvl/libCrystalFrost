// libcrystalfrost - the IFaceMediaSink that drives the library's faces through the media bridge's face_media op:
// LLViewerMediaTexture's addMediaToFace / removeMediaFromFace / setPlaying (llviewertexture.cpp) split the way Firestorm
// splits them. A face is marked as having media when added, but only switched to the media texture while that media is
// playing; stopping switches every face back to its own texture. Media worker thread only.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public sealed class BridgeFaceMediaSink : IFaceMediaSink
    {
        // media texture id -> the faces showing (or able to show) it
        private readonly Dictionary<LLUUID, HashSet<(LLUUID obj, int face)>> _faces =
            new Dictionary<LLUUID, HashSet<(LLUUID, int)>>();
        private readonly HashSet<LLUUID> _playing = new HashSet<LLUUID>();

        public void SetFaceMedia(LLUUID objectId, int face, LLUUID textureId)
        {
            if (!_faces.TryGetValue(textureId, out HashSet<(LLUUID, int)> set))
            {
                set = new HashSet<(LLUUID, int)>();
                _faces[textureId] = set;
            }
            set.Add((objectId, face));
            // addMediaToFace: "no need to add the face because the media is not in playing"
            if (_playing.Contains(textureId))
            {
                Send(objectId, face, textureId);
            }
        }

        public void ClearFaceMedia(LLUUID objectId, int face, LLUUID textureId)
        {
            if (_faces.TryGetValue(textureId, out HashSet<(LLUUID, int)> set))
            {
                set.Remove((objectId, face));
                if (set.Count == 0)
                {
                    _faces.Remove(textureId);
                    _playing.Remove(textureId); // "no face referencing to this media": stopPlaying
                }
            }
            Send(objectId, face, LLUUID.Null);
        }

        public void SetMediaPlaying(LLUUID textureId, bool playing)
        {
            if (playing ? !_playing.Add(textureId) : !_playing.Remove(textureId))
            {
                return; // nothing has changed
            }
            if (!_faces.TryGetValue(textureId, out HashSet<(LLUUID, int)> set))
            {
                return;
            }
            foreach ((LLUUID obj, int face) in set)
            {
                Send(obj, face, playing ? textureId : LLUUID.Null);
            }
        }

        private static void Send(LLUUID objectId, int face, LLUUID textureId)
        {
            JsonValue op = JsonValue.Object().Set("op", "face_media").Set("id", objectId).Set("face", face);
            op.Set("texture", textureId.notNull() ? textureId.ToString() : "");
            MediaNative.Op(op);
        }
    }
}
