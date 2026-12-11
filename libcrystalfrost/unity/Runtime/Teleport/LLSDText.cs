// libcrystalfrost - LLSDSerialize::deserialize for the text formats (llcommon/llsdserialize.cpp, llsdserialize_xml.cpp:
// LLSDNotationParser and LLSDXMLParser), read into the JSON DOM: maps become objects, arrays arrays, integers and
// reals numbers, booleans booleans, uuid / date / uri / string strings, binary {"b64"}. The binary format
// ("<? LLSD/Binary ?>") is not read (CF-PORT-NEXT(LLSD): no caller of the teleport port receives it).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Globalization;
using System.Text;
using System.Xml;

namespace CrystalFrost.Runtime.Teleport
{
    public static class LLSDText
    {
        /// <summary>LLSDSerialize::deserialize(): detects XML ("&lt;") or notation. Returns null on failure.</summary>
        public static JsonValue Deserialize(string text)
        {
            if (string.IsNullOrEmpty(text)) return null;
            string t = text.TrimStart();
            try
            {
                if (t.StartsWith("<? LLSD/Binary", StringComparison.Ordinal)) return null;
                if (t.StartsWith("<? llsd/notation ?>", StringComparison.OrdinalIgnoreCase))
                    t = t.Substring(t.IndexOf("?>", StringComparison.Ordinal) + 2);
                if (t.StartsWith("<", StringComparison.Ordinal)) return ParseXml(t);
                int p = 0;
                return ParseNotation(t, ref p);
            }
            catch (Exception)
            {
                return null;
            }
        }

        // ---- XML (LLSDXMLParser) ----

        public static JsonValue ParseXml(string xml)
        {
            var doc = new XmlDocument { XmlResolver = null };
            doc.LoadXml(xml);
            XmlElement root = doc.DocumentElement;
            if (root == null || root.Name != "llsd") return null;
            foreach (XmlNode n in root.ChildNodes)
            {
                if (n is XmlElement e) return FromXml(e);
            }
            return JsonValue.Null();
        }

        public static JsonValue FromXml(XmlElement e)
        {
            switch (e.Name)
            {
                case "map":
                {
                    JsonValue o = JsonValue.Object();
                    string key = null;
                    foreach (XmlNode n in e.ChildNodes)
                    {
                        if (!(n is XmlElement c)) continue;
                        if (c.Name == "key") key = c.InnerText;
                        else if (key != null)
                        {
                            o.Set(key, FromXml(c));
                            key = null;
                        }
                    }
                    return o;
                }
                case "array":
                {
                    JsonValue a = JsonValue.Array();
                    foreach (XmlNode n in e.ChildNodes)
                        if (n is XmlElement c) a.Add(FromXml(c));
                    return a;
                }
                case "integer":
                    return JsonValue.Number(long.TryParse(e.InnerText.Trim(), NumberStyles.Integer,
                        CultureInfo.InvariantCulture, out long l) ? l : 0);
                case "real":
                    return JsonValue.Number(double.TryParse(e.InnerText.Trim(), NumberStyles.Float,
                        CultureInfo.InvariantCulture, out double d) ? d : 0);
                case "boolean":
                {
                    string b = e.InnerText.Trim();
                    return JsonValue.Bool(b == "1" || b == "true");
                }
                case "binary":
                    return JsonValue.Object().Set("b64", e.InnerText.Trim());
                case "undef":
                    return JsonValue.Null();
                default: // string, uuid, date, uri
                    return JsonValue.String(e.InnerText);
            }
        }

        // ---- notation (LLSDNotationParser) ----

        private static void Ws(string s, ref int p)
        {
            while (p < s.Length && char.IsWhiteSpace(s[p])) p++;
        }

        private static JsonValue ParseNotation(string s, ref int p)
        {
            Ws(s, ref p);
            if (p >= s.Length) return null;
            char c = s[p];
            switch (c)
            {
                case '{':
                {
                    p++;
                    JsonValue o = JsonValue.Object();
                    while (true)
                    {
                        Ws(s, ref p);
                        if (p >= s.Length) return o;
                        if (s[p] == '}') { p++; return o; }
                        if (s[p] == ',') { p++; continue; }
                        string key = ParseNotationString(s, ref p);
                        Ws(s, ref p);
                        if (p < s.Length && s[p] == ':') p++;
                        o.Set(key, ParseNotation(s, ref p) ?? JsonValue.Null());
                    }
                }
                case '[':
                {
                    p++;
                    JsonValue a = JsonValue.Array();
                    while (true)
                    {
                        Ws(s, ref p);
                        if (p >= s.Length) return a;
                        if (s[p] == ']') { p++; return a; }
                        if (s[p] == ',') { p++; continue; }
                        a.Add(ParseNotation(s, ref p) ?? JsonValue.Null());
                    }
                }
                case '!': p++; return JsonValue.Null();
                case '0': p++; return JsonValue.Bool(false);
                case '1': p++; return JsonValue.Bool(true);
                case 't':
                case 'T':
                    p += string.CompareOrdinal(s, p, "true", 0, 4) == 0 || string.CompareOrdinal(s, p, "TRUE", 0, 4) == 0 ? 4 : 1;
                    return JsonValue.Bool(true);
                case 'f':
                case 'F':
                    p += string.CompareOrdinal(s, p, "false", 0, 5) == 0 || string.CompareOrdinal(s, p, "FALSE", 0, 5) == 0 ? 5 : 1;
                    return JsonValue.Bool(false);
                case 'i':
                {
                    p++;
                    int start = p;
                    while (p < s.Length && (char.IsDigit(s[p]) || s[p] == '-' || s[p] == '+')) p++;
                    long.TryParse(s.Substring(start, p - start), NumberStyles.Integer, CultureInfo.InvariantCulture, out long l);
                    return JsonValue.Number(l);
                }
                case 'r':
                {
                    p++;
                    int start = p;
                    while (p < s.Length && "+-0123456789.eEnaNA".IndexOf(s[p]) >= 0) p++;
                    double.TryParse(s.Substring(start, p - start), NumberStyles.Float, CultureInfo.InvariantCulture, out double d);
                    return JsonValue.Number(d);
                }
                case 'u':
                {
                    p++;
                    int len = Math.Min(36, s.Length - p);
                    string id = s.Substring(p, len);
                    p += len;
                    return JsonValue.String(id);
                }
                case 'b':
                {
                    // b64"..." or b16"..." or b(N)"raw"
                    p++;
                    if (p < s.Length && s[p] == '(')
                    {
                        string raw = ParseSized(s, ref p);
                        return JsonValue.Object().Set("b64", Convert.ToBase64String(Encoding.UTF8.GetBytes(raw)));
                    }
                    int start = p;
                    while (p < s.Length && char.IsDigit(s[p])) p++;
                    string enc = s.Substring(start, p - start);
                    string body = ParseQuoted(s, ref p);
                    if (enc == "16")
                    {
                        var bytes = new byte[body.Length / 2];
                        for (int i = 0; i < bytes.Length; i++)
                            bytes[i] = byte.Parse(body.Substring(i * 2, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture);
                        body = Convert.ToBase64String(bytes);
                    }
                    return JsonValue.Object().Set("b64", body);
                }
                case 'd':
                case 'l':
                    p++;
                    return JsonValue.String(ParseQuoted(s, ref p));
                case 's':
                    p++;
                    return JsonValue.String(ParseSized(s, ref p));
                case '\'':
                case '"':
                    return JsonValue.String(ParseQuoted(s, ref p));
                default:
                    p++;
                    return null;
            }
        }

        private static string ParseNotationString(string s, ref int p)
        {
            Ws(s, ref p);
            if (p < s.Length && s[p] == 's')
            {
                p++;
                return ParseSized(s, ref p);
            }
            return ParseQuoted(s, ref p);
        }

        // s(N)"raw" / b(N)"raw": N raw characters between the delimiters
        private static string ParseSized(string s, ref int p)
        {
            if (p >= s.Length || s[p] != '(') return string.Empty;
            int close = s.IndexOf(')', p);
            int.TryParse(s.Substring(p + 1, close - p - 1), NumberStyles.Integer, CultureInfo.InvariantCulture, out int n);
            p = close + 1;
            char q = s[p++];
            string raw = s.Substring(p, Math.Min(n, s.Length - p));
            p += raw.Length;
            if (p < s.Length && s[p] == q) p++;
            return raw;
        }

        // '...' or "..." with backslash escapes (LLSDNotationParser deserialize_string_delim)
        private static string ParseQuoted(string s, ref int p)
        {
            if (p >= s.Length) return string.Empty;
            char q = s[p++];
            var sb = new StringBuilder();
            while (p < s.Length)
            {
                char c = s[p++];
                if (c == q) break;
                if (c != '\\' || p >= s.Length) { sb.Append(c); continue; }
                char e = s[p++];
                switch (e)
                {
                    case 'a': sb.Append('\a'); break;
                    case 'b': sb.Append('\b'); break;
                    case 'f': sb.Append('\f'); break;
                    case 'n': sb.Append('\n'); break;
                    case 'r': sb.Append('\r'); break;
                    case 't': sb.Append('\t'); break;
                    case 'v': sb.Append('\v'); break;
                    case 'x':
                        if (p + 2 <= s.Length &&
                            int.TryParse(s.Substring(p, 2), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out int x))
                        {
                            sb.Append((char)x);
                            p += 2;
                        }
                        break;
                    default: sb.Append(e); break;
                }
            }
            return sb.ToString();
        }
    }
}
