// libcrystalfrost - P/Invoke for the API 71 wearable bridge (include/libcrystalfrost.h: cf_wearable_poll /
// cf_wearable_op; client/cf_wearable_bridge.h lists the events and ops). Lock-free on the library side; Unity's main
// thread is the one caller (LLAppearanceService).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System.Runtime.InteropServices;
using System.Text;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Appearance
{
    internal static class WearableNative
    {
        private const string Dll = "libcrystalfrost";

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_wearable_poll(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_wearable_op(byte[] json);

        // The receive buffer (one thread uses it), grown on demand (the param table is large).
        private static byte[] _buffer = new byte[256 * 1024];

        private static byte[] Z(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        public static void Op(JsonValue op) => cf_wearable_op(Z(op.ToString()));

        /// <summary>The next event's JSON, or null when there is none.</summary>
        public static string Poll()
        {
            int n = cf_wearable_poll(_buffer, _buffer.Length);
            if (n < 0)
            {
                _buffer = new byte[-n + 1024];
                n = cf_wearable_poll(_buffer, _buffer.Length);
            }
            return n > 0 ? Encoding.UTF8.GetString(_buffer, 0, n) : null;
        }
    }
}
