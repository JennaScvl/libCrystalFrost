// libcrystalfrost - LLViewerParcelMedia::mMediaFilterList, loadDomainFilterList and saveDomainFilterList
// (newview/llviewerparcelmedia.cpp, medialist.xml) shared by the two halves of the ported LLViewerParcelMedia: the
// audio half on the parcel music thread (unity/Runtime/Audio/MediaFilter.cs) and the media half on the media thread
// (LLViewerParcelMedia.cs).
// CF-DEVIATION: Firestorm has one LLViewerParcelMedia singleton on the main thread; here the halves run on two threads,
// so the one domain list they share is a copy-on-write array behind a lock (readers take the current array and never
// see it change; append / load swap in a new one) and the file is written under the same lock.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.IO;
using System.Security;
using System.Text;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public static class MediaFilterDomainList
    {
        private static readonly object sLock = new object();
        private static volatile JsonValue sList = JsonValue.Array();

        /// <summary>mMediaFilterList: the current array of {domain, action} maps (never modified once published).</summary>
        public static JsonValue List => sList;

        // gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, "medialist.xml")
        private static string FilterListPath(string perAccountDir) => Path.Combine(perAccountDir, "medialist.xml");

        /// <summary>mMediaFilterList.append(newmedia); saveDomainFilterList();</summary>
        public static void Append(string domain, string action, string perAccountDir)
        {
            lock (sLock)
            {
                JsonValue n = sList.Clone();
                n.Add(JsonValue.Object().Set("domain", domain ?? "").Set("action", action ?? ""));
                sList = n;
                SaveLocked(perAccountDir);
            }
        }

        public static void saveDomainFilterList(string perAccountDir)
        {
            lock (sLock) SaveLocked(perAccountDir);
        }

        private static void SaveLocked(string perAccountDir)
        {
            if (string.IsNullOrEmpty(perAccountDir)) return;
            string path = FilterListPath(perAccountDir);
            try
            {
                File.WriteAllText(path, ToPrettyXML(sList));
            }
            catch (Exception e)
            {
                MediaLog.Warn("MediaFilter", "Couldn't save " + path + ": " + e.Message);
            }
        }

        public static void loadDomainFilterList(string perAccountDir)
        {
            if (string.IsNullOrEmpty(perAccountDir)) return;
            string medialist_filename = FilterListPath(perAccountDir);
            lock (sLock)
            {
                try
                {
                    if (File.Exists(medialist_filename))
                    {
                        JsonValue v = LLSDText.Deserialize(File.ReadAllText(medialist_filename));
                        sList = v != null && v.IsArray ? v : JsonValue.Array();
                    }
                    else
                    {
                        // LLSDSerialize::toPrettyXML(emptyllsd)
                        sList = JsonValue.Array();
                        File.WriteAllText(medialist_filename, "<?xml version=\"1.0\" ?>\n<llsd>\n<undef />\n</llsd>\n");
                    }
                }
                catch (Exception e)
                {
                    MediaLog.Warn("MediaFilter", "Couldn't load " + medialist_filename + ": " + e.Message);
                }
            }
        }

        /// <summary>The "for each listed domain" lookup filterMediaUrl / filterAudioUrl share: the action or "".</summary>
        public static string FindAction(string media_url, string domain)
        {
            foreach (JsonValue it in sList.Items)
            {
                bool found = false;
                string listed_domain = it["domain"].AsString() ?? string.Empty;
                if (media_url == listed_domain)
                {
                    found = true;
                }
                else if (domain.Length >= listed_domain.Length)
                {
                    // std::string::rfind("") is domain.length() (a match); .NET's LastIndexOf("") is not
                    int pos = listed_domain.Length == 0 ? domain.Length
                        : domain.LastIndexOf(listed_domain, StringComparison.Ordinal);
                    if (pos >= 0 && pos == domain.Length - listed_domain.Length)
                    {
                        found = true;
                    }
                }
                if (found)
                {
                    return it["action"].AsString() ?? string.Empty;
                }
            }
            return string.Empty;
        }

        // LLSDSerialize::toPrettyXML for the list's shape (an array of {domain, action} string maps)
        private static string ToPrettyXML(JsonValue list)
        {
            var sb = new StringBuilder();
            sb.Append("<?xml version=\"1.0\" ?>\n<llsd>\n<array>\n");
            foreach (JsonValue item in list.Items)
            {
                sb.Append("    <map>\n");
                foreach (var kv in item.Members)
                {
                    sb.Append("      <key>").Append(SecurityElement.Escape(kv.Key)).Append("</key>\n");
                    sb.Append("      <string>").Append(SecurityElement.Escape(kv.Value.AsString() ?? "")).Append("</string>\n");
                }
                sb.Append("    </map>\n");
            }
            sb.Append("  </array>\n</llsd>\n");
            return sb.ToString();
        }

        /// <summary>LLViewerParcelMedia::extractDomain.</summary>
        public static string extractDomain(string url)
        {
            url = url ?? string.Empty;
            // First, find and strip any protocol prefix.
            int pos = url.IndexOf("//", StringComparison.Ordinal);
            if (pos >= 0)
            {
                url = url.Substring(pos + 2);
            }

            // Now, look for a / marking a local part; if there is one,
            //  strip it and anything after.
            pos = url.IndexOf('/');
            if (pos >= 0)
            {
                url = url.Substring(0, pos);
            }

            // If there's a user{,:password}@ part, remove it,
            pos = url.IndexOf('@');
            if (pos >= 0)
            {
                url = url.Substring(pos + 1);
            }

            // Finally, find and strip away any port number. This has to be done
            //  after the previous step, or else the extra : for the password,
            //  if supplied, will confuse things.
            pos = url.IndexOf(':');
            if (pos >= 0)
            {
                url = url.Substring(0, pos);
            }

            // Now map the whole thing to lowercase, since domain names aren't
            // case sensitive.
            return url.ToLowerInvariant();
        }
    }
}
