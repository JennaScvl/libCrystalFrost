// libcrystalfrost - P/Invoke for the API 65 calls the teleport port uses (include/libcrystalfrost.h: the generic
// message API, the agent snapshot, teleport ops / requests / status). Every call is lock-free on the library side and
// callable from the teleport worker thread.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Runtime.InteropServices;
using System.Text;

namespace CrystalFrost.Runtime.Teleport
{
    internal static class TeleportNative
    {
        private const string Dll = "libcrystalfrost";

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_msg_subscribe(byte[] message_name);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_msg_poll(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_msg_send(byte[] json);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_agent_snapshot(byte[] buffer, int capacity, uint have_serial, out uint serial);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_teleport_op(byte[] json);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int cf_teleport_poll_request(byte[] buffer, int capacity);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void cf_teleport_publish_status(byte[] json);

        // The worker's receive buffer (one thread uses it), grown on demand.
        private static byte[] _buffer = new byte[16 * 1024];

        private static byte[] Z(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            return b;
        }

        public static void Subscribe(string messageName) => cf_msg_subscribe(Z(messageName));
        public static void Send(JsonValue message) => cf_msg_send(Z(message.ToString()));
        public static void Op(JsonValue op) => cf_teleport_op(Z(op.ToString()));
        public static void PublishStatus(JsonValue status) => cf_teleport_publish_status(Z(status.ToString()));

        public static string PollMessage() => Poll(cf_msg_poll);
        public static string PollRequest() => Poll(cf_teleport_poll_request);

        private static string Poll(Func<byte[], int, int> poll)
        {
            int n = poll(_buffer, _buffer.Length);
            if (n < 0)
            {
                _buffer = new byte[-n + 1024];
                n = poll(_buffer, _buffer.Length);
            }
            return n > 0 ? Encoding.UTF8.GetString(_buffer, 0, n) : null;
        }

        /// <summary>The snapshot's JSON when it changed since <paramref name="serial"/> (updated), else null.</summary>
        public static string Snapshot(ref uint serial)
        {
            int n = cf_agent_snapshot(_buffer, _buffer.Length, serial, out uint s);
            if (n < 0)
            {
                _buffer = new byte[-n + 1024];
                n = cf_agent_snapshot(_buffer, _buffer.Length, serial, out s);
            }
            if (n <= 0) return null;
            serial = s;
            return Encoding.UTF8.GetString(_buffer, 0, n);
        }
    }
}
