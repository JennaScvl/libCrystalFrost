// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.UI.Xui
{
    public readonly struct SkinTexture
    {
        public readonly string File;
        public readonly int ScaleLeft, ScaleTop, ScaleRight, ScaleBottom;

        public SkinTexture(string file, int left, int top, int right, int bottom)
        {
            File = file;
            ScaleLeft = left;
            ScaleTop = top;
            ScaleRight = right;
            ScaleBottom = bottom;
        }

        public bool HasScale => ScaleLeft != 0 || ScaleTop != 0 || ScaleRight != 0 || ScaleBottom != 0;
    }

    public static partial class XuiSkin
    {
        private static Dictionary<string, SkinTexture> _textures;

        public static bool TryGetTexture(string name, out SkinTexture texture)
        {
            if (_textures == null)
            {
                _textures = new Dictionary<string, SkinTexture>(StringComparer.Ordinal);
                AddTextures(_textures);
            }
            if (string.IsNullOrEmpty(name))
            {
                texture = default;
                return false;
            }
            return _textures.TryGetValue(name, out texture);
        }

        public static IEnumerable<string> TextureFileCandidates(string file, string skin, string theme)
        {
            if (!string.IsNullOrEmpty(skin) && !string.IsNullOrEmpty(theme))
            {
                yield return "skins/" + skin + "/themes/" + theme + "/textures/" + file;
            }
            if (!string.IsNullOrEmpty(skin) && skin != "default")
            {
                yield return "skins/" + skin + "/textures/" + file;
            }
            yield return "skins/default/textures/" + file;
        }
    }
}
