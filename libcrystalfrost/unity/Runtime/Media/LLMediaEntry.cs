// libcrystalfrost - llprimitive/llmediaentry.{h,cpp} (LLMediaEntry: a face's shared media settings) in C#.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Text;
using System.Text.RegularExpressions;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>LLMediaEntry. LLSD is the JSON DOM (<see cref="JsonValue" />), as everywhere in the C# ports.</summary>
    public sealed class LLMediaEntry : IEquatable<LLMediaEntry>
    {
        public enum MediaControls
        {
            STANDARD = 0,
            MINI
        }

        // LLSD keys. Do not change!
        public const string ALT_IMAGE_ENABLE_KEY = "alt_image_enable";
        public const string CONTROLS_KEY = "controls";
        public const string CURRENT_URL_KEY = "current_url";
        public const string HOME_URL_KEY = "home_url";
        public const string AUTO_LOOP_KEY = "auto_loop";
        public const string AUTO_PLAY_KEY = "auto_play";
        public const string AUTO_SCALE_KEY = "auto_scale";
        public const string AUTO_ZOOM_KEY = "auto_zoom";
        public const string FIRST_CLICK_INTERACT_KEY = "first_click_interact";
        public const string WIDTH_PIXELS_KEY = "width_pixels";
        public const string HEIGHT_PIXELS_KEY = "height_pixels";
        // "security" fields
        public const string WHITELIST_ENABLE_KEY = "whitelist_enable";
        public const string WHITELIST_KEY = "whitelist";
        // "permissions" fields
        public const string PERMS_INTERACT_KEY = "perms_interact";
        public const string PERMS_CONTROL_KEY = "perms_control";

        public enum Fields
        {
            ALT_IMAGE_ENABLE_ID = 0,
            CONTROLS_ID = 1,
            CURRENT_URL_ID = 2,
            HOME_URL_ID = 3,
            AUTO_LOOP_ID = 4,
            AUTO_PLAY_ID = 5,
            AUTO_SCALE_ID = 6,
            AUTO_ZOOM_ID = 7,
            FIRST_CLICK_INTERACT_ID = 8,
            WIDTH_PIXELS_ID = 9,
            HEIGHT_PIXELS_ID = 10,
            WHITELIST_ENABLE_ID = 11,
            WHITELIST_ID = 12,
            PERMS_INTERACT_ID = 13,
            PERMS_CONTROL_ID = 14,
            PARAM_MAX_ID = PERMS_CONTROL_ID
        }

        public const byte PERM_NONE = 0x0;
        public const byte PERM_OWNER = 0x1;
        public const byte PERM_GROUP = 0x2;
        public const byte PERM_ANYONE = 0x4;
        public const byte PERM_ALL = PERM_OWNER | PERM_GROUP | PERM_ANYONE;
        public const byte PERM_MASK = PERM_OWNER | PERM_GROUP | PERM_ANYONE;

        public const uint MAX_URL_LENGTH = 1024;
        public const uint MAX_WHITELIST_SIZE = 1024;
        public const uint MAX_WHITELIST_COUNT = 64;
        public const ushort MAX_WIDTH_PIXELS = 2048;
        public const ushort MAX_HEIGHT_PIXELS = 2048;

        // lllslconstants.h
        public const uint LSL_STATUS_OK = 0;
        public const uint LSL_STATUS_MALFORMED_PARAMS = 1000;
        public const uint LSL_STATUS_TYPE_MISMATCH = 1001;
        public const uint LSL_STATUS_BOUNDS_ERROR = 1002;
        public const uint LSL_STATUS_NOT_FOUND = 1003;
        public const uint LSL_STATUS_NOT_SUPPORTED = 1004;
        public const uint LSL_STATUS_INTERNAL_ERROR = 1999;
        public const uint LSL_STATUS_WHITELIST_FAILED = 2001;

        private const string DEFAULT_URL_PREFIX = "https://";

        private bool mAltImageEnable;
        private MediaControls mControls = MediaControls.STANDARD;
        private string mCurrentURL = "";
        private string mHomeURL = "";
        private bool mAutoLoop;
        private bool mAutoPlay;
        private bool mAutoScale;
        private bool mAutoZoom;
        private bool mFirstClickInteract;
        private ushort mWidthPixels;
        private ushort mHeightPixels;
        private bool mWhiteListEnable;
        private List<string> mWhiteList = new List<string>();
        private byte mPermsInteract = PERM_ALL;
        private byte mPermsControl = PERM_ALL;
        private LLUUID? mMediaID; // temporary id assigned to media on the viewer

        public LLMediaEntry()
        {
        }

        /// <summary>The copy constructor: everything but the media ID (a copy gets its own).</summary>
        public LLMediaEntry(LLMediaEntry rhs)
        {
            CopyFrom(rhs);
        }

        /// <summary>operator=</summary>
        public void CopyFrom(LLMediaEntry rhs)
        {
            if (ReferenceEquals(this, rhs)) return;
            // "general" fields
            mAltImageEnable = rhs.mAltImageEnable;
            mControls = rhs.mControls;
            mCurrentURL = rhs.mCurrentURL;
            mHomeURL = rhs.mHomeURL;
            mAutoLoop = rhs.mAutoLoop;
            mAutoPlay = rhs.mAutoPlay;
            mAutoScale = rhs.mAutoScale;
            mAutoZoom = rhs.mAutoZoom;
            mFirstClickInteract = rhs.mFirstClickInteract;
            mWidthPixels = rhs.mWidthPixels;
            mHeightPixels = rhs.mHeightPixels;
            // "security" fields
            mWhiteListEnable = rhs.mWhiteListEnable;
            mWhiteList = new List<string>(rhs.mWhiteList);
            // "permissions" fields
            mPermsInteract = rhs.mPermsInteract;
            mPermsControl = rhs.mPermsControl;
        }

        // ---- LLSD ----

        public JsonValue AsLLSD()
        {
            JsonValue sd = JsonValue.Object();
            AsLLSD(sd);
            return sd;
        }

        public void AsLLSD(JsonValue sd)
        {
            // "general" fields
            sd.Set(ALT_IMAGE_ENABLE_KEY, mAltImageEnable);
            sd.Set(CONTROLS_KEY, (int)mControls);
            sd.Set(CURRENT_URL_KEY, mCurrentURL);
            sd.Set(HOME_URL_KEY, mHomeURL);
            sd.Set(AUTO_LOOP_KEY, mAutoLoop);
            sd.Set(AUTO_PLAY_KEY, mAutoPlay);
            sd.Set(AUTO_SCALE_KEY, mAutoScale);
            sd.Set(AUTO_ZOOM_KEY, mAutoZoom);
            sd.Set(FIRST_CLICK_INTERACT_KEY, mFirstClickInteract);
            sd.Set(WIDTH_PIXELS_KEY, (int)mWidthPixels);
            sd.Set(HEIGHT_PIXELS_KEY, (int)mHeightPixels);
            // "security" fields
            sd.Set(WHITELIST_ENABLE_KEY, mWhiteListEnable);
            // sd.erase(WHITELIST_KEY), then append each: an empty whitelist leaves the key undefined
            if (mWhiteList.Count > 0)
            {
                JsonValue list = JsonValue.Array();
                foreach (string entry in mWhiteList) list.Add(JsonValue.String(entry));
                sd.Set(WHITELIST_KEY, list);
            }
            else
            {
                sd.Set(WHITELIST_KEY, JsonValue.Null());
            }
            // "permissions" fields
            sd.Set(PERMS_INTERACT_KEY, (int)mPermsInteract);
            sd.Set(PERMS_CONTROL_KEY, (int)mPermsControl);
        }

        public static bool CheckLLSD(JsonValue sd)
        {
            if (sd == null || sd.IsNull) return true;
            var temp = new LLMediaEntry();
            return temp.FromLLSDInternal(sd, true);
        }

        public void FromLLSD(JsonValue sd) => FromLLSDInternal(sd, true);

        public void MergeFromLLSD(JsonValue sd) => FromLLSDInternal(sd, false);

        // LLSD's undefined reads as false / 0 / ""
        private static JsonValue Get(JsonValue sd, string key) =>
            sd != null && sd.Has(key) ? sd[key] : JsonValue.Null();

        private static bool B(JsonValue v) => v != null && !v.IsNull && v.AsBool();
        private static int I(JsonValue v) => v == null || v.IsNull ? 0 : v.AsInt();
        private static string S(JsonValue v) => v == null || v.IsNull ? "" : v.AsString() ?? "";
        private static bool Has(JsonValue sd, string key) => sd != null && sd.Has(key);

        // Returns true if NO failures to set occurred. A failure does not stop setting the other fields.
        private bool FromLLSDInternal(JsonValue sd, bool overwrite)
        {
            uint status = LSL_STATUS_OK;

            // "general" fields
            if (overwrite || Has(sd, ALT_IMAGE_ENABLE_KEY))
                status |= SetAltImageEnable(B(Get(sd, ALT_IMAGE_ENABLE_KEY)));
            if (overwrite || Has(sd, CONTROLS_KEY))
                status |= SetControls((MediaControls)I(Get(sd, CONTROLS_KEY)));
            if (overwrite || Has(sd, CURRENT_URL_KEY))
                // Don't check whitelist
                status |= SetCurrentURLInternal(S(Get(sd, CURRENT_URL_KEY)), false);
            if (overwrite || Has(sd, HOME_URL_KEY))
                status |= SetHomeURL(S(Get(sd, HOME_URL_KEY)));
            if (overwrite || Has(sd, AUTO_LOOP_KEY))
                status |= SetAutoLoop(B(Get(sd, AUTO_LOOP_KEY)));
            if (overwrite || Has(sd, AUTO_PLAY_KEY))
                status |= SetAutoPlay(B(Get(sd, AUTO_PLAY_KEY)));
            if (overwrite || Has(sd, AUTO_SCALE_KEY))
                status |= SetAutoScale(B(Get(sd, AUTO_SCALE_KEY)));
            if (overwrite || Has(sd, AUTO_ZOOM_KEY))
                status |= SetAutoZoom(B(Get(sd, AUTO_ZOOM_KEY)));
            if (overwrite || Has(sd, FIRST_CLICK_INTERACT_KEY))
                status |= SetFirstClickInteract(B(Get(sd, FIRST_CLICK_INTERACT_KEY)));
            if (overwrite || Has(sd, WIDTH_PIXELS_KEY))
                status |= SetWidthPixels(unchecked((ushort)I(Get(sd, WIDTH_PIXELS_KEY))));
            if (overwrite || Has(sd, HEIGHT_PIXELS_KEY))
                status |= SetHeightPixels(unchecked((ushort)I(Get(sd, HEIGHT_PIXELS_KEY))));

            // "security" fields
            if (overwrite || Has(sd, WHITELIST_ENABLE_KEY))
                status |= SetWhiteListEnable(B(Get(sd, WHITELIST_ENABLE_KEY)));
            if (overwrite || Has(sd, WHITELIST_KEY))
                status |= SetWhiteList(Get(sd, WHITELIST_KEY));

            // "permissions" fields
            if (overwrite || Has(sd, PERMS_INTERACT_KEY))
                status |= SetPermsInteract((byte)(0xff & I(Get(sd, PERMS_INTERACT_KEY))));
            if (overwrite || Has(sd, PERMS_CONTROL_KEY))
                status |= SetPermsControl((byte)(0xff & I(Get(sd, PERMS_CONTROL_KEY))));

            return status == LSL_STATUS_OK;
        }

        // ---- getters ----

        public bool AltImageEnable => mAltImageEnable;
        public MediaControls Controls => mControls;
        public string CurrentURL => mCurrentURL;
        public string HomeURL => mHomeURL;
        public bool AutoLoop => mAutoLoop;
        public bool AutoPlay => mAutoPlay;
        public bool AutoScale => mAutoScale;
        public bool AutoZoom => mAutoZoom;
        public bool FirstClickInteract => mFirstClickInteract;
        public ushort WidthPixels => mWidthPixels;
        public ushort HeightPixels => mHeightPixels;
        public bool WhiteListEnable => mWhiteListEnable;
        public IReadOnlyList<string> WhiteList => mWhiteList;
        public byte PermsInteract => mPermsInteract;
        public byte PermsControl => mPermsControl;

        // ---- setters (LSL status codes) ----

        public uint SetAltImageEnable(bool v) { mAltImageEnable = v; return LSL_STATUS_OK; }
        public uint SetAutoLoop(bool v) { mAutoLoop = v; return LSL_STATUS_OK; }
        public uint SetAutoPlay(bool v) { mAutoPlay = v; return LSL_STATUS_OK; }
        public uint SetAutoScale(bool v) { mAutoScale = v; return LSL_STATUS_OK; }
        public uint SetAutoZoom(bool v) { mAutoZoom = v; return LSL_STATUS_OK; }
        public uint SetFirstClickInteract(bool v) { mFirstClickInteract = v; return LSL_STATUS_OK; }
        public uint SetWhiteListEnable(bool v) { mWhiteListEnable = v; return LSL_STATUS_OK; }

        public uint SetControls(MediaControls controls)
        {
            if (controls == MediaControls.STANDARD || controls == MediaControls.MINI)
            {
                mControls = controls;
                return LSL_STATUS_OK;
            }
            return LSL_STATUS_BOUNDS_ERROR;
        }

        public uint SetCurrentURL(string currentUrl) => SetCurrentURLInternal(currentUrl, true);

        private uint SetCurrentURLInternal(string currentUrl, bool checkWhitelist)
        {
            if (!checkWhitelist || CheckCandidateUrl(currentUrl))
                return SetStringFieldWithLimit(ref mCurrentURL, currentUrl, MAX_URL_LENGTH);
            return LSL_STATUS_WHITELIST_FAILED;
        }

        public uint SetHomeURL(string homeUrl) => SetStringFieldWithLimit(ref mHomeURL, homeUrl, MAX_URL_LENGTH);

        public uint SetWidthPixels(ushort width)
        {
            if (width > MAX_WIDTH_PIXELS) return LSL_STATUS_BOUNDS_ERROR;
            mWidthPixels = width;
            return LSL_STATUS_OK;
        }

        public uint SetHeightPixels(ushort height)
        {
            if (height > MAX_HEIGHT_PIXELS) return LSL_STATUS_BOUNDS_ERROR;
            mHeightPixels = height;
            return LSL_STATUS_OK;
        }

        public uint SetPermsInteract(byte val)
        {
            mPermsInteract = (byte)(val & PERM_MASK);
            return LSL_STATUS_OK;
        }

        public uint SetPermsControl(byte val)
        {
            mPermsControl = (byte)(val & PERM_MASK);
            return LSL_STATUS_OK;
        }

        public uint SetWhiteList(IReadOnlyList<string> whitelist)
        {
            // First count to make sure the size constraint is not violated
            long size = 0;
            uint count = 0;
            foreach (string entry in whitelist)
            {
                size += Utf8Length(entry) + 1; // Include one for \0
                count++;
                if (size > MAX_WHITELIST_SIZE || count > MAX_WHITELIST_COUNT)
                    return LSL_STATUS_BOUNDS_ERROR;
            }
            mWhiteList = new List<string>(whitelist);
            return LSL_STATUS_OK;
        }

        /// <summary>Takes an LLSD array; undefined clears the whitelist.</summary>
        public uint SetWhiteList(JsonValue whitelist)
        {
            if (whitelist == null || whitelist.IsNull)
            {
                mWhiteList.Clear();
                return LSL_STATUS_OK;
            }
            if (whitelist.IsArray)
            {
                var entries = new List<string>();
                long size = 0;
                uint count = 0;
                foreach (JsonValue item in whitelist.Items)
                {
                    string entry = S(item);
                    size += Utf8Length(entry) + 1; // Include one for \0
                    count++;
                    if (size > MAX_WHITELIST_SIZE || count > MAX_WHITELIST_COUNT)
                        return LSL_STATUS_BOUNDS_ERROR;
                    entries.Add(entry);
                }
                mWhiteList = entries;
                return LSL_STATUS_OK;
            }
            return LSL_STATUS_MALFORMED_PARAMS;
        }

        private static uint SetStringFieldWithLimit(ref string field, string value, uint limit)
        {
            value ??= "";
            if (Utf8Length(value) > limit) return LSL_STATUS_BOUNDS_ERROR;
            field = value;
            return LSL_STATUS_OK;
        }

        // std::string::length() counts bytes
        private static int Utf8Length(string s) => Encoding.UTF8.GetByteCount(s ?? "");

        /// <summary>Lazily generated, per entry (copies get their own).</summary>
        public LLUUID MediaID
        {
            get
            {
                if (mMediaID == null) mMediaID = LLUUID.Generate();
                return mMediaID.Value;
            }
        }

        // ---- whitelist ----

        public bool CheckCandidateUrl(string url) =>
            !WhiteListEnable || CheckUrlAgainstWhitelist(url, WhiteList);

        public static bool CheckUrlAgainstWhitelist(string url, IReadOnlyList<string> whitelist)
        {
            bool passes = true;
            // no entries? Don't check
            if (whitelist.Count > 0)
            {
                passes = false;
                // Use lluri to see if there is a path part in the candidate URL. No path? Assume "/"
                var candidate = new LLURI(url ?? "");
                foreach (string filter in whitelist)
                {
                    var filterUri = new LLURI(filter);
                    bool schemePasses = PatternMatch(candidate.Scheme, filterUri.Scheme);
                    if (filterUri.Scheme.Length == 0)
                        filterUri = new LLURI(DEFAULT_URL_PREFIX + filter);
                    bool authorityPasses = PatternMatch(candidate.Authority, filterUri.Authority);
                    bool pathPasses = PatternMatch(candidate.EscapedPath, filterUri.EscapedPath);
                    if (schemePasses && authorityPasses && pathPasses)
                    {
                        passes = true;
                        break;
                    }
                }
            }
            return passes;
        }

        // Given 'str', prefix all instances of any character in 'chars' with 'prefix'
        private static string PrefixWith(string str, string chars, string prefix)
        {
            var sb = new StringBuilder(str.Length * 2);
            foreach (char c in str)
            {
                if (chars.IndexOf(c) >= 0) sb.Append(prefix);
                sb.Append(c);
            }
            return sb.ToString();
        }

        private static bool PatternMatch(string candidate, string pattern)
        {
            // If the pattern is empty, it matches
            if (string.IsNullOrEmpty(pattern)) return true;
            // 'pattern' is a glob pattern, we only accept '*' chars
            // Escape perl's regexp chars with a backslash, except all "*" chars
            string expression = PrefixWith(pattern, ".[{()\\+?|^$", "\\");
            expression = PrefixWith(expression, "*", ".");
            // case-insensitive, whole-string matching (ll_regex_match = boost::regex_match)
            try
            {
                return Regex.IsMatch(candidate ?? "", "^(?:" + expression + ")$",
                    RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
            }
            catch (ArgumentException)
            {
                return false; // ll_regex_match catches and logs, returning false
            }
        }

        // ---- equality ----

        public bool Equals(LLMediaEntry rhs)
        {
            if (rhs is null) return false;
            return mAltImageEnable == rhs.mAltImageEnable &&
                   mControls == rhs.mControls &&
                   mCurrentURL == rhs.mCurrentURL &&
                   mHomeURL == rhs.mHomeURL &&
                   mAutoLoop == rhs.mAutoLoop &&
                   mAutoPlay == rhs.mAutoPlay &&
                   mAutoScale == rhs.mAutoScale &&
                   mAutoZoom == rhs.mAutoZoom &&
                   mFirstClickInteract == rhs.mFirstClickInteract &&
                   mWidthPixels == rhs.mWidthPixels &&
                   mHeightPixels == rhs.mHeightPixels &&
                   mWhiteListEnable == rhs.mWhiteListEnable &&
                   ListEquals(mWhiteList, rhs.mWhiteList) &&
                   mPermsInteract == rhs.mPermsInteract &&
                   mPermsControl == rhs.mPermsControl;
        }

        public override bool Equals(object obj) => obj is LLMediaEntry e && Equals(e);

        public override int GetHashCode() => (mCurrentURL ?? "").GetHashCode() ^ (mHomeURL ?? "").GetHashCode();

        public static bool operator ==(LLMediaEntry a, LLMediaEntry b) =>
            ReferenceEquals(a, b) || (a is not null && a.Equals(b));

        public static bool operator !=(LLMediaEntry a, LLMediaEntry b) => !(a == b);

        private static bool ListEquals(List<string> a, List<string> b)
        {
            if (a.Count != b.Count) return false;
            for (int i = 0; i < a.Count; i++)
                if (a[i] != b[i]) return false;
            return true;
        }
    }

    /// <summary>
    /// The parts of llcommon/lluri.cpp the media code uses: LLURI(escaped_str) splits scheme : opaque, then
    /// authority and path for the hierarchical schemes; scheme(), authority() (unescaped), escapedPath(),
    /// escapedQuery().
    /// </summary>
    public sealed class LLURI
    {
        public string Scheme { get; } = "";
        public string EscapedOpaque { get; } = "";
        public string EscapedAuthority { get; } = "";
        public string EscapedPath { get; } = "";
        public string EscapedQuery { get; } = "";

        public LLURI(string escaped)
        {
            escaped ??= "";
            int delim = escaped.IndexOf(':');
            if (delim < 0)
            {
                Scheme = "";
                EscapedOpaque = escaped;
            }
            else
            {
                Scheme = escaped.Substring(0, delim);
                EscapedOpaque = escaped.Substring(delim + 1);
            }

            // parseAuthorityAndPathUsingOpaque()
            string path = "";
            if (Scheme == "http" || Scheme == "https" || Scheme == "hop" || Scheme == "ftp" ||
                Scheme == "secondlife" || Scheme == "x-grid-location-info")
            {
                string o = EscapedOpaque;
                if (o.StartsWith("//", StringComparison.Ordinal))
                {
                    int slash = o.IndexOf('/', 2);
                    int query = o.IndexOf('?', 2);
                    if (slash < 0 && query < 0)
                    {
                        EscapedAuthority = o.Substring(2);
                        path = "";
                    }
                    else if (query < 0)
                    {
                        EscapedAuthority = o.Substring(2, slash - 2);
                        path = o.Substring(slash);
                    }
                    else if (slash < 0 || query < slash)
                    {
                        EscapedAuthority = o.Substring(2, query - 2);
                        path = o.Substring(query); // query broken out below
                    }
                    else
                    {
                        EscapedAuthority = o.Substring(2, slash - 2);
                        path = o.Substring(slash);
                    }
                }
            }

            int q = path.IndexOf('?');
            if (q >= 0)
            {
                EscapedQuery = path.Substring(q + 1);
                path = path.Substring(0, q);
            }
            EscapedPath = path;
        }

        public string Authority => Unescape(EscapedAuthority);

        /// <summary>LLURI::unescape: %XX decoded; a bad or cut-short escape is kept as written.</summary>
        public static string Unescape(string str)
        {
            var bytes = new List<byte>(str.Length);
            byte[] raw = Encoding.UTF8.GetBytes(str);
            for (int i = 0; i < raw.Length; i++)
            {
                byte c = raw[i];
                if (c != (byte)'%')
                {
                    bytes.Add(c);
                    continue;
                }
                if (++i >= raw.Length) break;
                if (IsHex(raw[i]))
                {
                    byte v = (byte)(Nybble(raw[i]) << 4);
                    if (++i >= raw.Length) break;
                    if (IsHex(raw[i]))
                    {
                        bytes.Add((byte)(v | Nybble(raw[i])));
                    }
                    else
                    {
                        bytes.Add(v);
                        bytes.Add(raw[i]);
                    }
                }
                else
                {
                    bytes.Add((byte)'%');
                    bytes.Add(raw[i]);
                }
            }
            return Encoding.UTF8.GetString(bytes.ToArray());
        }

        private static bool IsHex(byte c) => (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');

        private static int Nybble(byte c) => c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
    }
}
