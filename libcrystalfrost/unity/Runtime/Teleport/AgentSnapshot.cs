// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;

namespace CrystalFrost.Runtime.Teleport
{
    public enum ETeleportState
    {
        TELEPORT_NONE = 0,
        TELEPORT_START = 1,
        TELEPORT_REQUESTED = 2,
        TELEPORT_MOVING = 3,
        TELEPORT_START_ARRIVAL = 4,
        TELEPORT_ARRIVING = 5,
        TELEPORT_LOCAL = 6,
        TELEPORT_PENDING = 7,
    }

    public sealed class AgentSnapshot
    {
        public JsonValue Root { get; private set; } = JsonValue.Object();
        public uint Serial;
        public long ReceivedAtMs;

        public bool Poll()
        {
            string json = TeleportNative.Snapshot(ref Serial);
            if (json == null) return false;
            JsonValue v = JsonValue.Parse(json);
            if (!v.IsObject) return false;
            Root = v;
            ReceivedAtMs = TpClock.Ms;
            return true;
        }

        public LLUUID AgentId => Root["agent_id"].AsUUID();
        public LLUUID SessionId => Root["session_id"].AsUUID();
        public bool StartupStarted => Root["startup_started"].AsBool();
        public bool LoggedIn => Root["logged_in"].AsBool();

        public JsonValue Region => Root["region"];
        public bool HasRegion => Region.IsObject;
        public ulong RegionHandle => Region["handle"].AsULong();
        public LLUUID RegionId => Region["id"].AsUUID();
        public string RegionName => Region["name"].AsString();
        public LLVector3d RegionOriginGlobal => Region["origin_global"].AsVec3d();
        public float RegionWidth => Region.Has("width") ? (float)Region["width"].AsDouble() : 256f;

        public LLVector3d PositionGlobal => Root["position_global"].AsVec3d();
        public LLVector3 PositionAgent => Root["position_agent"].AsVec3();

        public bool IsGodlike => Root["godlike"].AsBool();
        public bool IsTeen => Root["is_teen"].AsBool();
        public bool IsMature => Root["is_mature"].AsBool();
        public bool IsAdult => Root["is_adult"].AsBool();
        public bool PrefersPG => Root["prefers_pg"].AsBool();
        public bool PrefersMature => Root["prefers_mature"].AsBool();
        public bool PrefersAdult => Root["prefers_adult"].AsBool();
        public bool MaturitySynced => !Root.Has("maturity_synced") || Root["maturity_synced"].AsBool();
        public bool Sitting => Root["sitting"].AsBool();
        public bool DoNotDisturb => Root["do_not_disturb"].AsBool();
        public ETeleportState TeleportState => (ETeleportState)Root["teleport_state"].AsInt();
        public bool TeleportKeepsLookAt => Root["teleport_keeps_look_at"].AsBool();
        public bool InSecondLife => Root["in_second_life"].AsBool();
        public bool BridgeCanUse => Root["bridge_can_use"].AsBool();
        public long TeleportOpsDone => Root.Has("teleport_ops_done") ? Root["teleport_ops_done"].AsLong() : -1;

        public JsonValue Setting(string name) => Root["settings"][name];
        public bool SettingBool(string name, bool fallback = false) =>
            Root["settings"].Has(name) ? Setting(name).AsBool() : fallback;
        public string SettingString(string name) => Setting(name).AsString();
        public double SettingNumber(string name, double fallback = 0) =>
            Root["settings"].Has(name) ? Setting(name).AsDouble() : fallback;

        public JsonValue Rlv => Root["rlv"];
        public bool RlvEnabled => Rlv["enabled"].AsBool();
        public bool RlvCanCancelTp => !Rlv.Has("can_cancel_tp") || Rlv["can_cancel_tp"].AsBool();
        public bool RlvForceTp => Rlv["force_tp"].AsBool();
    }
}
