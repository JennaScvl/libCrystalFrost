// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Runtime.InteropServices;
using System.Text;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    internal static class MediaNative
    {
        private const string Dll = "libcrystalfrost";

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_media_poll(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_media_op(byte[] json);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_media_snapshot(byte[] buffer, int capacity, uint have_serial, out uint serial);

        private static byte[] _buffer = new byte[16 * 1024];

        private static byte[] Z(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        public static void Op(JsonValue op) => cf_media_op(Z(op.ToString()));

        public static string Poll()
        {
            int n = cf_media_poll(_buffer, _buffer.Length);
            if (n < 0)
            {
                _buffer = new byte[-n + 1024];
                n = cf_media_poll(_buffer, _buffer.Length);
            }
            return n > 0 ? Encoding.UTF8.GetString(_buffer, 0, n) : null;
        }

        public static string Snapshot(ref uint serial)
        {
            int n = cf_media_snapshot(_buffer, _buffer.Length, serial, out uint s);
            if (n < 0)
            {
                _buffer = new byte[-n + 1024];
                n = cf_media_snapshot(_buffer, _buffer.Length, serial, out s);
            }
            if (n <= 0) return null;
            serial = s;
            return Encoding.UTF8.GetString(_buffer, 0, n);
        }
    }
}
