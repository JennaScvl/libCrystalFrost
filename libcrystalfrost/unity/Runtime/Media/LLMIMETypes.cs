// libcrystalfrost - newview/llmimetypes.{h,cpp} in C#: implType / getDefaultMimeType, with the table from
// skins/default/xui/en/mime_types.xml (the <impl> of each <mimetype>/<scheme>, and <defaultimpl>).
// CF-DEVIATION: the table is compiled in instead of parsed from the skin XML at startup (only the impl column is used
// by the shared-media core; labels, widget types and icons are UI and come later with the media UI).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Media
{
    public static class LLMIMETypes
    {
        private const string DEFAULT_MIME_TYPE = "none/none";
        private const string sDefaultImpl = "media_plugin_cef";

        // std::map lookups are exact matches ("audio/*" only matches that literal string, as in Firestorm).
        private static readonly Dictionary<string, string> sMap = new Dictionary<string, string>
        {
            { "rtsp", "media_plugin_libvlc" },
            { "example", "media_plugin_example" },
            { "libvlc", "media_plugin_libvlc" },
            { "blank", "media_plugin_cef" },
            { "none/none", "media_plugin_cef" },
            { "audio/*", "media_plugin_libvlc" },
            { "video/*", "media_plugin_libvlc" },
            { "image/*", "media_plugin_cef" },
            { "video/vnd.secondlife.qt.legacy", "media_plugin_libvlc" },
            { "application/javascript", "media_plugin_cef" },
            { "application/ogg", "media_plugin_cef" },
            { "application/pdf", "media_plugin_cef" },
            { "application/postscript", "media_plugin_cef" },
            { "application/rtf", "media_plugin_cef" },
            { "application/smil", "media_plugin_cef" },
            { "application/xhtml+xml", "media_plugin_cef" },
            { "application/x-director", "media_plugin_cef" },
            // mime_types.xml lists application/octet-stream twice; both say libvlc (the later one wins in the map)
            { "application/octet-stream", "media_plugin_libvlc" },
            { "audio/mid", "media_plugin_cef" },
            { "audio/mpeg", "media_plugin_libvlc" },
            { "audio/x-aiff", "media_plugin_libvlc" },
            { "audio/x-wav", "media_plugin_libvlc" },
            { "image/bmp", "media_plugin_cef" },
            { "image/gif", "media_plugin_cef" },
            { "image/jpeg", "media_plugin_cef" },
            { "image/png", "media_plugin_cef" },
            { "image/svg+xml", "media_plugin_cef" },
            { "image/tiff", "media_plugin_cef" },
            { "text/html", "media_plugin_cef" },
            { "text/plain", "media_plugin_cef" },
            { "text/xml", "media_plugin_cef" },
            { "video/mpeg", "media_plugin_libvlc" },
            { "video/mp4", "media_plugin_libvlc" },
            { "video/x-flv", "media_plugin_libvlc" },
            { "video/quicktime", "media_plugin_libvlc" },
            { "video/x-ms-asf", "media_plugin_libvlc" },
            { "video/x-ms-wmv", "media_plugin_cef" },
            { "video/x-msvideo", "media_plugin_libvlc" },
        };

        // static
        public static string implType(string mime_type)
        {
            if (mime_type != null && sMap.TryGetValue(mime_type, out string impl))
            {
                return impl;
            }
            else
            {
                return sDefaultImpl;
            }
        }

        // static
        public static string getDefaultMimeType() => DEFAULT_MIME_TYPE;
    }
}
