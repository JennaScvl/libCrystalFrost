// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public sealed class BridgeFaceMediaSink : IFaceMediaSink
    {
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
                    _playing.Remove(textureId);
                }
            }
            Send(objectId, face, LLUUID.Null);
        }

        public void SetMediaPlaying(LLUUID textureId, bool playing)
        {
            if (playing ? !_playing.Add(textureId) : !_playing.Remove(textureId))
            {
                return;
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
