// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// The skin's image names (textures/textures.xml, as LLUIImageList loads them; written by the generator), and the
// lookup order of their files (LLDir::findSkinnedFilename: the theme, the skin, then "default").

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.UI.Xui
{
    /// <summary>A skin image: its file under textures/ and its 9-slice scale rectangle (pixels; all 0: none).</summary>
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

        /// <summary>The image named in XUI / commands.xml ("Command_Chat_Icon"), if the skin has it.</summary>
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

        /// <summary>
        /// The relative paths to try for a texture file, most specific first (skins/&lt;skin&gt;/themes/&lt;theme&gt;/textures,
        /// skins/&lt;skin&gt;/textures, skins/default/textures).
        /// </summary>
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
