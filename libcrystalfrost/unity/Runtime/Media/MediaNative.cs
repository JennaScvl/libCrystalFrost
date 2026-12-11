// libcrystalfrost - P/Invoke for the API 67 media bridge (include/libcrystalfrost.h: cf_media_poll / cf_media_op /
// cf_media_snapshot; client/cf_media_bridge.h lists the events, ops and snapshot fields). Lock-free on the library side;
// the media worker thread is the one caller.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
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

        // The worker's receive buffer (one thread uses it), grown on demand.
        private static byte[] _buffer = new byte[16 * 1024];

        private static byte[] Z(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        public static void Op(JsonValue op) => cf_media_op(Z(op.ToString()));

        /// <summary>The next event's JSON, or null when there is none.</summary>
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

        /// <summary>The snapshot's JSON when it changed since <paramref name="serial"/> (updated), else null.</summary>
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
