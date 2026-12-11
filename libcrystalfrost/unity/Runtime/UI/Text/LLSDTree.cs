// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Not Firestorm: readers that turn an LLSD document (as JSON from the library, or LLSD XML as in
// keywords_lsl_default.xml) into the plain tree LLKeywords::initialize takes: maps are SortedDictionary<string, object>
// (ordinal, the iteration order of LLSD's std::map), arrays List<object>, scalars string / bool / LLSDJson.Number /
// null (undefined). LLKeywords reads scalars as LLSD::asString would (integer "%d", real "%lg", boolean "true" / "").

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Xml;

namespace CrystalFrost.Runtime.UI.Text
{
    /// <summary>JSON (as LlsdToJson writes it) to the LLSD tree.</summary>
    public static class LLSDJson
    {
        /// <summary>A JSON number, kept with whether it was written as an integer (LLSD integer vs real).</summary>
        public readonly struct Number
        {
            public readonly double Value;
            public readonly bool IsInteger;

            public Number(double value, bool isInteger)
            {
                Value = value;
                IsInteger = isInteger;
            }

            /// <summary>LLSD::asString: ImplInteger "%d", ImplReal "%lg".</summary>
            public string AsString()
            {
                if (IsInteger && Value >= int.MinValue && Value <= int.MaxValue)
                {
                    return ((int)Value).ToString(CultureInfo.InvariantCulture);
                }
                return FormatReal(Value);
            }
        }

        /// <summary>printf("%lg"): six significant digits, trailing zeros dropped, exponent form outside 1e-4..1e6.</summary>
        public static string FormatReal(double d)
        {
            if (double.IsNaN(d)) return "nan";
            if (double.IsPositiveInfinity(d)) return "inf";
            if (double.IsNegativeInfinity(d)) return "-inf";
            if (d == 0) return 1 / d < 0 ? "-0" : "0";
            // the exponent after rounding to 6 significant digits
            string e = d.ToString("E5", CultureInfo.InvariantCulture);     // -d.ddddde+xxx
            int ePos = e.IndexOf('E');
            int exp = int.Parse(e.Substring(ePos + 1), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture);
            if (exp < -4 || exp >= 6)
            {
                string mant = e.Substring(0, ePos);
                if (mant.IndexOf('.') >= 0)
                {
                    mant = mant.TrimEnd('0').TrimEnd('.');
                }
                return mant + "e" + (exp < 0 ? "-" : "+") + Math.Abs(exp).ToString("00", CultureInfo.InvariantCulture);
            }
            string f = d.ToString("F" + Math.Max(0, 5 - exp), CultureInfo.InvariantCulture);
            if (f.IndexOf('.') >= 0)
            {
                f = f.TrimEnd('0').TrimEnd('.');
            }
            return f;
        }

        public static object Parse(string json)
        {
            if (json == null)
            {
                throw new FormatException("null");
            }
            int i = 0;
            object v = Value(json, ref i);
            White(json, ref i);
            if (i != json.Length)
            {
                throw new FormatException("trailing characters at " + i);
            }
            return v;
        }

        private static void White(string s, ref int i)
        {
            while (i < s.Length && char.IsWhiteSpace(s[i])) i++;
        }

        private static void Expect(string s, ref int i, char c)
        {
            if (i >= s.Length || s[i] != c)
            {
                throw new FormatException("expected '" + c + "' at " + i);
            }
            i++;
        }

        private static object Value(string s, ref int i)
        {
            White(s, ref i);
            if (i >= s.Length)
            {
                throw new FormatException("unexpected end");
            }
            char c = s[i];
            if (c == '{')
            {
                i++;
                var map = new SortedDictionary<string, object>(StringComparer.Ordinal);
                White(s, ref i);
                if (i < s.Length && s[i] == '}')
                {
                    i++;
                    return map;
                }
                while (true)
                {
                    White(s, ref i);
                    string key = Str(s, ref i);
                    White(s, ref i);
                    Expect(s, ref i, ':');
                    map[key] = Value(s, ref i);
                    White(s, ref i);
                    if (i < s.Length && s[i] == ',')
                    {
                        i++;
                        continue;
                    }
                    Expect(s, ref i, '}');
                    return map;
                }
            }
            if (c == '[')
            {
                i++;
                var list = new List<object>();
                White(s, ref i);
                if (i < s.Length && s[i] == ']')
                {
                    i++;
                    return list;
                }
                while (true)
                {
                    list.Add(Value(s, ref i));
                    White(s, ref i);
                    if (i < s.Length && s[i] == ',')
                    {
                        i++;
                        continue;
                    }
                    Expect(s, ref i, ']');
                    return list;
                }
            }
            if (c == '"')
            {
                return Str(s, ref i);
            }
            if (Word(s, ref i, "true")) return true;
            if (Word(s, ref i, "false")) return false;
            if (Word(s, ref i, "null")) return null;
            int start = i;
            bool integer = true;
            while (i < s.Length && (char.IsDigit(s[i]) || "+-.eE".IndexOf(s[i]) >= 0))
            {
                if (s[i] == '.' || s[i] == 'e' || s[i] == 'E')
                {
                    integer = false;
                }
                i++;
            }
            if (i == start || !double.TryParse(s.Substring(start, i - start), NumberStyles.Float, CultureInfo.InvariantCulture, out double d))
            {
                throw new FormatException("bad value at " + start);
            }
            return new Number(d, integer);
        }

        private static bool Word(string s, ref int i, string w)
        {
            if (i + w.Length <= s.Length && string.CompareOrdinal(s, i, w, 0, w.Length) == 0)
            {
                i += w.Length;
                return true;
            }
            return false;
        }

        private static string Str(string s, ref int i)
        {
            Expect(s, ref i, '"');
            var sb = new StringBuilder();
            while (true)
            {
                if (i >= s.Length)
                {
                    throw new FormatException("unterminated string");
                }
                char c = s[i++];
                if (c == '"')
                {
                    return sb.ToString();
                }
                if (c != '\\')
                {
                    sb.Append(c);
                    continue;
                }
                if (i >= s.Length)
                {
                    throw new FormatException("bad escape");
                }
                char e = s[i++];
                switch (e)
                {
                    case '"': sb.Append('"'); break;
                    case '\\': sb.Append('\\'); break;
                    case '/': sb.Append('/'); break;
                    case 'b': sb.Append('\b'); break;
                    case 'f': sb.Append('\f'); break;
                    case 'n': sb.Append('\n'); break;
                    case 'r': sb.Append('\r'); break;
                    case 't': sb.Append('\t'); break;
                    case 'u':
                        if (i + 4 > s.Length)
                        {
                            throw new FormatException("bad \\u escape");
                        }
                        sb.Append((char)int.Parse(s.Substring(i, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture));
                        i += 4;
                        break;
                    default:
                        throw new FormatException("bad escape \\" + e);
                }
            }
        }
    }

    /// <summary>LLSD XML (llsdserialize_xml.cpp's format) to the same tree as <see cref="LLSDJson"/>.</summary>
    public static class LLSDXml
    {
        public static object Parse(string xml)
        {
            var doc = new XmlDocument();
            doc.LoadXml(xml);
            XmlElement root = doc.DocumentElement;
            if (root == null)
            {
                return null;
            }
            if (root.Name == "llsd")
            {
                foreach (XmlNode n in root.ChildNodes)
                {
                    if (n is XmlElement e)
                    {
                        return Value(e);
                    }
                }
                return null;
            }
            return Value(root);
        }

        private static object Value(XmlElement e)
        {
            switch (e.Name)
            {
                case "map":
                {
                    var map = new SortedDictionary<string, object>(StringComparer.Ordinal);
                    string key = null;
                    foreach (XmlNode n in e.ChildNodes)
                    {
                        if (!(n is XmlElement c))
                        {
                            continue;
                        }
                        if (c.Name == "key")
                        {
                            key = c.InnerText;
                        }
                        else if (key != null)
                        {
                            map[key] = Value(c);
                            key = null;
                        }
                    }
                    return map;
                }
                case "array":
                {
                    var list = new List<object>();
                    foreach (XmlNode n in e.ChildNodes)
                    {
                        if (n is XmlElement c)
                        {
                            list.Add(Value(c));
                        }
                    }
                    return list;
                }
                case "integer":
                    return new LLSDJson.Number(int.TryParse(e.InnerText.Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out int iv) ? iv : 0, true);
                case "real":
                    return new LLSDJson.Number(double.TryParse(e.InnerText.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out double dv) ? dv : 0.0, false);
                case "boolean":
                {
                    string t = e.InnerText.Trim();
                    return t == "1" || t == "true";
                }
                case "undef":
                    return null;
                default:    // string, uuid, uri, date, binary: their text
                    return e.InnerText;
            }
        }
    }
}
