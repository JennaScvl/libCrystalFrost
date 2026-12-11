// libcrystalfrost - a compact JSON DOM, parser and writer for the teleport port (the package references no JSON
// library). Also the target of the LLSD text parsers (LLSDText.cs), as Firestorm's LLSD maps onto it.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace CrystalFrost.Runtime.Teleport
{
    public enum JsonKind { Null, Bool, Number, String, Array, Object }

    /// <summary>A JSON value. Missing keys and out-of-range indices read as <see cref="Undefined"/> (never null).</summary>
    public sealed class JsonValue
    {
        public static readonly JsonValue Undefined = new JsonValue(JsonKind.Null);

        public JsonKind Kind { get; private set; }
        private bool _bool;
        private double _num;
        private string _str;
        private List<JsonValue> _arr;
        private Dictionary<string, JsonValue> _obj;
        private List<string> _order;

        private JsonValue(JsonKind kind) { Kind = kind; }

        public static JsonValue Null() => new JsonValue(JsonKind.Null);
        public static JsonValue Bool(bool v) => new JsonValue(JsonKind.Bool) { _bool = v };
        public static JsonValue Number(double v) => new JsonValue(JsonKind.Number) { _num = v };
        public static JsonValue String(string v) => v == null ? Null() : new JsonValue(JsonKind.String) { _str = v };
        public static JsonValue Array() => new JsonValue(JsonKind.Array) { _arr = new List<JsonValue>() };
        public static JsonValue Object() => new JsonValue(JsonKind.Object)
        { _obj = new Dictionary<string, JsonValue>(), _order = new List<string>() };

        public static JsonValue Vec(double x, double y, double z) =>
            Array().Add(Number(x)).Add(Number(y)).Add(Number(z));

        public bool IsNull => Kind == JsonKind.Null;
        public bool IsObject => Kind == JsonKind.Object;
        public bool IsArray => Kind == JsonKind.Array;
        public int Count => Kind == JsonKind.Array ? _arr.Count : Kind == JsonKind.Object ? _obj.Count : 0;

        public JsonValue this[string key]
        {
            get
            {
                if (Kind == JsonKind.Object && key != null && _obj.TryGetValue(key, out JsonValue v)) return v;
                return Undefined;
            }
        }

        public JsonValue this[int index] =>
            Kind == JsonKind.Array && index >= 0 && index < _arr.Count ? _arr[index] : Undefined;

        public bool Has(string key) => Kind == JsonKind.Object && _obj.ContainsKey(key);

        public IEnumerable<JsonValue> Items => Kind == JsonKind.Array ? _arr : (IEnumerable<JsonValue>)System.Array.Empty<JsonValue>();

        public IEnumerable<KeyValuePair<string, JsonValue>> Members
        {
            get
            {
                if (Kind != JsonKind.Object) yield break;
                foreach (string k in _order) yield return new KeyValuePair<string, JsonValue>(k, _obj[k]);
            }
        }

        public JsonValue Set(string key, JsonValue value)
        {
            if (Kind != JsonKind.Object) throw new InvalidOperationException("not an object");
            if (!_obj.ContainsKey(key)) _order.Add(key);
            _obj[key] = value ?? Null();
            return this;
        }

        public JsonValue Set(string key, string v) => Set(key, String(v));
        public JsonValue Set(string key, bool v) => Set(key, Bool(v));
        public JsonValue Set(string key, double v) => Set(key, Number(v));
        public JsonValue Set(string key, int v) => Set(key, Number(v));
        public JsonValue Set(string key, uint v) => Set(key, Number(v));
        public JsonValue Set(string key, LLUUID v) => Set(key, String(v.ToString()));

        public JsonValue Add(JsonValue value)
        {
            if (Kind != JsonKind.Array) throw new InvalidOperationException("not an array");
            _arr.Add(value ?? Null());
            return this;
        }

        public JsonValue Clone()
        {
            switch (Kind)
            {
                case JsonKind.Array:
                {
                    JsonValue a = Array();
                    foreach (JsonValue v in _arr) a.Add(v.Clone());
                    return a;
                }
                case JsonKind.Object:
                {
                    JsonValue o = Object();
                    foreach (string k in _order) o.Set(k, _obj[k].Clone());
                    return o;
                }
                default:
                    return new JsonValue(Kind) { _bool = _bool, _num = _num, _str = _str };
            }
        }

        // ---- typed reads (LLSD-like conversions) ----

        public bool AsBool()
        {
            switch (Kind)
            {
                case JsonKind.Bool: return _bool;
                case JsonKind.Number: return _num != 0;
                case JsonKind.String: return _str == "true" || _str == "1";
                default: return false;
            }
        }

        public double AsDouble()
        {
            switch (Kind)
            {
                case JsonKind.Number: return _num;
                case JsonKind.Bool: return _bool ? 1 : 0;
                case JsonKind.String:
                    return double.TryParse(_str, NumberStyles.Float, CultureInfo.InvariantCulture, out double d) ? d : 0;
                default: return 0;
            }
        }

        public int AsInt() => (int)AsLong();
        public uint AsUInt() => unchecked((uint)AsLong());

        public long AsLong()
        {
            if (Kind == JsonKind.String && long.TryParse(_str, NumberStyles.Integer, CultureInfo.InvariantCulture, out long l))
                return l;
            double d = AsDouble();
            return d >= long.MaxValue ? long.MaxValue : d <= long.MinValue ? long.MinValue : (long)d;
        }

        /// <summary>U64 fields travel as decimal strings.</summary>
        public ulong AsULong()
        {
            if (Kind == JsonKind.String && ulong.TryParse(_str, NumberStyles.Integer, CultureInfo.InvariantCulture, out ulong u))
                return u;
            double d = AsDouble();
            return d <= 0 ? 0 : (ulong)d;
        }

        public string AsString()
        {
            switch (Kind)
            {
                case JsonKind.String: return _str;
                case JsonKind.Number: return _num.ToString("R", CultureInfo.InvariantCulture);
                case JsonKind.Bool: return _bool ? "true" : "false";
                case JsonKind.Object:
                    // Fixed / Variable message fields: {"b64": raw bytes}; text fields carry a trailing NUL
                    if (Has("b64")) return BytesToString(AsBytes());
                    return string.Empty;
                default: return string.Empty;
            }
        }

        public byte[] AsBytes()
        {
            if (Kind == JsonKind.Object && Has("b64"))
            {
                try { return Convert.FromBase64String(this["b64"].AsString()); }
                catch (FormatException) { return System.Array.Empty<byte>(); }
            }
            if (Kind == JsonKind.String) return Encoding.UTF8.GetBytes(_str);
            return System.Array.Empty<byte>();
        }

        /// <summary>ll_safe_string: the bytes up to the first NUL, as UTF-8.</summary>
        public static string BytesToString(byte[] bytes)
        {
            int n = System.Array.IndexOf(bytes, (byte)0);
            if (n < 0) n = bytes.Length;
            return Encoding.UTF8.GetString(bytes, 0, n);
        }

        public LLUUID AsUUID()
        {
            LLUUID.TryParse(AsString(), out LLUUID id);
            return id;
        }

        public LLVector3d AsVec3d()
        {
            if (Kind != JsonKind.Array) return LLVector3d.zero;
            return new LLVector3d(this[0].AsDouble(), this[1].AsDouble(), this[2].AsDouble());
        }

        public LLVector3 AsVec3()
        {
            if (Kind != JsonKind.Array) return LLVector3.zero;
            return new LLVector3((float)this[0].AsDouble(), (float)this[1].AsDouble(), (float)this[2].AsDouble());
        }

        public static JsonValue Vec(LLVector3d v) => Vec(v.X, v.Y, v.Z);
        public static JsonValue Vec(LLVector3 v) => Vec(v.X, v.Y, v.Z);

        public override string ToString() => JsonWriter.Write(this);

        // ---- parsing ----

        public static JsonValue Parse(string text)
        {
            if (string.IsNullOrEmpty(text)) return Undefined;
            int pos = 0;
            JsonValue v = ParseValue(text, ref pos);
            return v ?? Undefined;
        }

        private static void SkipWs(string s, ref int p)
        {
            while (p < s.Length && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) p++;
        }

        private static JsonValue ParseValue(string s, ref int p)
        {
            SkipWs(s, ref p);
            if (p >= s.Length) return null;
            char c = s[p];
            if (c == '{')
            {
                p++;
                JsonValue o = Object();
                SkipWs(s, ref p);
                if (p < s.Length && s[p] == '}') { p++; return o; }
                while (p < s.Length)
                {
                    SkipWs(s, ref p);
                    if (p >= s.Length || s[p] != '"') return o;
                    string key = ParseString(s, ref p);
                    SkipWs(s, ref p);
                    if (p < s.Length && s[p] == ':') p++;
                    JsonValue v = ParseValue(s, ref p) ?? Null();
                    o.Set(key, v);
                    SkipWs(s, ref p);
                    if (p < s.Length && s[p] == ',') { p++; continue; }
                    if (p < s.Length && s[p] == '}') { p++; break; }
                    break;
                }
                return o;
            }
            if (c == '[')
            {
                p++;
                JsonValue a = Array();
                SkipWs(s, ref p);
                if (p < s.Length && s[p] == ']') { p++; return a; }
                while (p < s.Length)
                {
                    JsonValue v = ParseValue(s, ref p);
                    if (v == null) break;
                    a.Add(v);
                    SkipWs(s, ref p);
                    if (p < s.Length && s[p] == ',') { p++; continue; }
                    if (p < s.Length && s[p] == ']') { p++; break; }
                    break;
                }
                return a;
            }
            if (c == '"') return String(ParseString(s, ref p));
            if (string.CompareOrdinal(s, p, "true", 0, 4) == 0) { p += 4; return Bool(true); }
            if (string.CompareOrdinal(s, p, "false", 0, 5) == 0) { p += 5; return Bool(false); }
            if (string.CompareOrdinal(s, p, "null", 0, 4) == 0) { p += 4; return Null(); }
            int start = p;
            while (p < s.Length && "+-0123456789.eE".IndexOf(s[p]) >= 0) p++;
            if (p == start) { p++; return null; }
            double.TryParse(s.Substring(start, p - start), NumberStyles.Float, CultureInfo.InvariantCulture, out double d);
            return Number(d);
        }

        private static string ParseString(string s, ref int p)
        {
            p++; // opening quote
            var sb = new StringBuilder();
            while (p < s.Length)
            {
                char c = s[p++];
                if (c == '"') break;
                if (c != '\\') { sb.Append(c); continue; }
                if (p >= s.Length) break;
                char e = s[p++];
                switch (e)
                {
                    case 'n': sb.Append('\n'); break;
                    case 'r': sb.Append('\r'); break;
                    case 't': sb.Append('\t'); break;
                    case 'b': sb.Append('\b'); break;
                    case 'f': sb.Append('\f'); break;
                    case 'u':
                        if (p + 4 <= s.Length &&
                            int.TryParse(s.Substring(p, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out int cp))
                        {
                            sb.Append((char)cp);
                            p += 4;
                        }
                        break;
                    default: sb.Append(e); break;
                }
            }
            return sb.ToString();
        }
    }

    public static class JsonWriter
    {
        public static string Write(JsonValue v)
        {
            var sb = new StringBuilder();
            Write(sb, v);
            return sb.ToString();
        }

        private static void Write(StringBuilder sb, JsonValue v)
        {
            switch (v.Kind)
            {
                case JsonKind.Null: sb.Append("null"); break;
                case JsonKind.Bool: sb.Append(v.AsBool() ? "true" : "false"); break;
                case JsonKind.Number:
                {
                    double d = v.AsDouble();
                    if (double.IsNaN(d) || double.IsInfinity(d)) d = 0;
                    if (d == Math.Floor(d) && Math.Abs(d) < 1e15) sb.Append(((long)d).ToString(CultureInfo.InvariantCulture));
                    else sb.Append(d.ToString("R", CultureInfo.InvariantCulture));
                    break;
                }
                case JsonKind.String: WriteString(sb, v.AsString()); break;
                case JsonKind.Array:
                {
                    sb.Append('[');
                    bool first = true;
                    foreach (JsonValue i in v.Items)
                    {
                        if (!first) sb.Append(',');
                        first = false;
                        Write(sb, i);
                    }
                    sb.Append(']');
                    break;
                }
                case JsonKind.Object:
                {
                    sb.Append('{');
                    bool first = true;
                    foreach (KeyValuePair<string, JsonValue> m in v.Members)
                    {
                        if (!first) sb.Append(',');
                        first = false;
                        WriteString(sb, m.Key);
                        sb.Append(':');
                        Write(sb, m.Value);
                    }
                    sb.Append('}');
                    break;
                }
            }
        }

        private static void WriteString(StringBuilder sb, string s)
        {
            sb.Append('"');
            foreach (char c in s ?? string.Empty)
            {
                switch (c)
                {
                    case '"': sb.Append("\\\""); break;
                    case '\\': sb.Append("\\\\"); break;
                    case '\n': sb.Append("\\n"); break;
                    case '\r': sb.Append("\\r"); break;
                    case '\t': sb.Append("\\t"); break;
                    default:
                        if (c < 0x20) sb.Append("\\u").Append(((int)c).ToString("x4", CultureInfo.InvariantCulture));
                        else sb.Append(c);
                        break;
                }
            }
            sb.Append('"');
        }
    }
}
