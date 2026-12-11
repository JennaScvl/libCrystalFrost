// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcommon/lluuid.cpp/.h: the subset the
// character ports use (16 bytes, byte-wise ordering, string parse and format).

using System;

namespace CrystalFrost.Runtime
{
    /// <summary>
    /// lluuid.h LLUUID: 16 bytes. Ordering (operator&lt;) is byte-wise from mData[0], as Firestorm's, so std::map&lt;LLUUID,
    /// ...&gt; iteration order is reproduced by sorting with <see cref="CompareTo"/>.
    /// </summary>
    public readonly struct LLUUID : IEquatable<LLUUID>, IComparable<LLUUID>
    {
        public const int UUID_BYTES = 16;
        public const int UUID_STR_LENGTH = 37;

        // CF-DEVIATION: two ulongs (big-endian packed mData[0..7] / mData[8..15]) instead of U8 mData[16], so the
        // struct is blittable and compares in one or two steps; byte-wise ordering is preserved by the big-endian packing.
        private readonly ulong mHi;
        private readonly ulong mLo;

        public static readonly LLUUID Null = default;

        public LLUUID(ulong hi, ulong lo)
        {
            mHi = hi;
            mLo = lo;
        }

        /// <summary>LLUUID(const std::string&amp;): set(in_string) (a bad string gives the null id).</summary>
        public LLUUID(string in_string)
        {
            this = Parse(in_string);
        }

        /// <summary>From 16 bytes in mData order.</summary>
        public LLUUID(ReadOnlySpan<byte> data)
        {
            ulong hi = 0, lo = 0;
            for (int i = 0; i < 8; i++)
            {
                hi = (hi << 8) | data[i];
                lo = (lo << 8) | data[i + 8];
            }
            mHi = hi;
            mLo = lo;
        }

        /// <summary>
        /// LLUUID::generate(). CF-DEVIATION: a random (version 4) UUID instead of Firestorm's MD5 of the time, the MAC
        /// address and a counter; callers only need a viewer-local unique id.
        /// </summary>
        public static LLUUID Generate()
        {
            return new LLUUID(Guid.NewGuid().ToByteArray());
        }

        public byte this[int i] => i < 8 ? (byte)(mHi >> ((7 - i) * 8)) : (byte)(mLo >> ((15 - i) * 8));

        public bool isNull() => mHi == 0 && mLo == 0;

        public bool notNull() => mHi != 0 || mLo != 0;

        /// <summary>
        /// LLUUID::set(const std::string&amp; in_string, bool emit): the 36-character form, or the old 35-character form
        /// missing the last dash; anything else (or a bad digit) gives the null id and false. An empty string gives null
        /// and true.
        /// </summary>
        public static bool TryParse(string in_string, out LLUUID id)
        {
            id = Null;
            bool broken_format = false;
            if (string.IsNullOrEmpty(in_string))
            {
                return true;
            }
            if (in_string.Length != UUID_STR_LENGTH - 1)
            {
                if (in_string.Length == UUID_STR_LENGTH - 2)
                {
                    broken_format = true;
                }
                else
                {
                    return false;
                }
            }

            Span<byte> data = stackalloc byte[UUID_BYTES];
            int cur_pos = 0;
            for (int i = 0; i < UUID_BYTES; i++)
            {
                if (i == 4 || i == 6 || i == 8 || i == 10)
                {
                    cur_pos++;
                    if (broken_format && i == 10)
                    {
                        cur_pos--;
                    }
                }
                int hi = HexValue(in_string[cur_pos]);
                if (hi < 0)
                {
                    return false;
                }
                cur_pos++;
                int lo = HexValue(in_string[cur_pos]);
                if (lo < 0)
                {
                    return false;
                }
                data[i] = (byte)((hi << 4) + lo);
                cur_pos++;
            }
            id = new LLUUID(data);
            return true;
        }

        public static LLUUID Parse(string in_string)
        {
            TryParse(in_string, out LLUUID id);
            return id;
        }

        private static int HexValue(char c)
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + c - 'a';
            if (c >= 'A' && c <= 'F') return 10 + c - 'A';
            return -1;
        }

        /// <summary>LLUUID::asString(): lower-case 8-4-4-4-12.</summary>
        public string asString()
        {
            Span<char> s = stackalloc char[36];
            const string hex = "0123456789abcdef";
            int p = 0;
            for (int i = 0; i < UUID_BYTES; i++)
            {
                if (i == 4 || i == 6 || i == 8 || i == 10)
                {
                    s[p++] = '-';
                }
                byte b = this[i];
                s[p++] = hex[b >> 4];
                s[p++] = hex[b & 0xF];
            }
            return new string(s);
        }

        public override string ToString() => asString();

        /// <summary>operator&lt; (lluuid.h): byte-wise from mData[0].</summary>
        public int CompareTo(LLUUID other)
        {
            if (mHi != other.mHi)
            {
                return mHi < other.mHi ? -1 : 1;
            }
            if (mLo != other.mLo)
            {
                return mLo < other.mLo ? -1 : 1;
            }
            return 0;
        }

        public bool Equals(LLUUID other) => mHi == other.mHi && mLo == other.mLo;
        public override bool Equals(object obj) => obj is LLUUID o && Equals(o);
        public override int GetHashCode() => (mHi ^ (mLo * 0x9E3779B97F4A7C15UL)).GetHashCode();
        public static bool operator ==(LLUUID a, LLUUID b) => a.Equals(b);
        public static bool operator !=(LLUUID a, LLUUID b) => !a.Equals(b);
        public static bool operator <(LLUUID a, LLUUID b) => a.CompareTo(b) < 0;
        public static bool operator >(LLUUID a, LLUUID b) => a.CompareTo(b) > 0;
    }
}
