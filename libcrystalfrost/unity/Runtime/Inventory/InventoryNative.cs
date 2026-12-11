// libcrystalfrost - P/Invoke for the API 70 inventory bridge (include/libcrystalfrost.h: cf_inventory_poll /
// cf_inventory_op; client/cf_inventory_bridge.h lists the events and ops). Lock-free on the library side: cf_inventory_op
// only enqueues, cf_inventory_poll never waits. The one poller is LLInventoryModel.Pump on Unity's main thread.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Runtime.InteropServices;
using System.Text;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Inventory
{
    internal static class InventoryNative
    {
        private const string Dll = "libcrystalfrost";

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_inventory_poll(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_inventory_op(byte[] json);

        // The poller's receive buffer (one thread uses it), grown on demand (a dump chunk is ~1000 records).
        private static byte[] _buffer = new byte[256 * 1024];

        private static byte[] Z(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        /// <summary>Queues an op for the library thread; never blocks.</summary>
        public static void Op(JsonValue op) => cf_inventory_op(Z(op.ToString()));

        /// <summary>The next event's JSON, or null when there is none.</summary>
        public static string Poll()
        {
            int n = cf_inventory_poll(_buffer, _buffer.Length);
            if (n < 0)
            {
                _buffer = new byte[-n + 1024];
                n = cf_inventory_poll(_buffer, _buffer.Length);
            }
            return n > 0 ? Encoding.UTF8.GetString(_buffer, 0, n) : null;
        }
    }
}
