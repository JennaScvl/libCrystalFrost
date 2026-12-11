// Part of libcrystalfrost (LGPL 2.1). Shared plumbing of the C# outfit port (unity/Runtime/Outfits): the timers and
// idle callbacks Firestorm's appearance code runs on (lltimer.h LLTimer, llcallbacklist.h doOnIdleOneTime /
// doOnIdleRepeating / doAfterInterval), the native ops the port sends through the API 72 wearable bridge
// (client/cf_wearable_bridge.h), and the library state it reads (the "self_state" event: gAgent / gAgentAvatarp /
// gSavedSettings / LLGestureMgr values the native side owns).
//
// Main thread only. Everything here is driven by OutfitService.Tick (LLAppearanceService.Tick).
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Inventory;
using System.Diagnostics;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Outfits
{
    /// <summary>lltimer.h LLTimer: elapsed time and an optional expiry.</summary>
    public sealed class LLTimer
    {
        private static readonly Stopwatch sClock = Stopwatch.StartNew();
        private double mStart = Now;
        private double mExpiry = -1;
        private bool mStarted = true;

        public static double Now => sClock.Elapsed.TotalSeconds;

        public void reset() { mStart = Now; }
        public void start() { reset(); mStarted = true; }
        public void stop() { mStarted = false; }
        public bool getStarted() => mStarted;
        public float getElapsedTimeF32() => (float)(Now - mStart);

        /// <summary>LLTimer::setTimerExpirySec: expires that long after now.</summary>
        public void setTimerExpirySec(float seconds) { mExpiry = Now + seconds; }

        public bool hasExpired() => mExpiry >= 0 && Now >= mExpiry;
    }

    /// <summary>
    /// llcallbacklist.h: gIdleCallbacks' one-time and repeating functions, and doAfterInterval. Run once per frame
    /// from OutfitService.Tick, in the order they were added (as Firestorm's LLCallbackList).
    /// </summary>
    public static class LLIdleCallbacks
    {
        private struct Entry
        {
            public Func<bool> Func;     // returns true when done
            public double NotBefore;
        }

        private static readonly List<Entry> sEntries = new List<Entry>();

        /// <summary>doOnIdleOneTime: func runs once at the next idle.</summary>
        public static void doOnIdleOneTime(Action func)
        {
            if (func == null) return;
            sEntries.Add(new Entry { Func = () => { func(); return true; }, NotBefore = 0 });
        }

        /// <summary>doOnIdleRepeating: func runs each idle until it returns true.</summary>
        public static void doOnIdleRepeating(Func<bool> func)
        {
            if (func == null) return;
            sEntries.Add(new Entry { Func = func, NotBefore = 0 });
        }

        /// <summary>doAfterInterval: func runs once, seconds from now.</summary>
        public static void doAfterInterval(Action func, float seconds)
        {
            if (func == null) return;
            sEntries.Add(new Entry { Func = () => { func(); return true; }, NotBefore = LLTimer.Now + seconds });
        }

        internal static void Run()
        {
            if (sEntries.Count == 0) return;
            double now = LLTimer.Now;
            // the entries of this pass; those added while running wait for the next idle
            Entry[] pass = sEntries.ToArray();
            sEntries.Clear();
            var keep = new List<Entry>();
            foreach (Entry e in pass)
            {
                if (e.NotBefore > now)
                {
                    keep.Add(e);
                    continue;
                }
                bool done = true;
                try
                {
                    done = e.Func();
                }
                catch (Exception ex)
                {
                    OutfitService.LogWarning("idle callback: " + ex);
                }
                if (!done) keep.Add(e);
            }
            sEntries.InsertRange(0, keep);
        }

        internal static void Clear() => sEntries.Clear();
    }

    /// <summary>
    /// The native side of the outfit port: the API 72 wearable bridge ops (client/cf_wearable_bridge.h). Every op is
    /// queued and run on the library thread in order.
    /// </summary>
    public static class OutfitNative
    {
        private static long sNextRequest;

        internal static long NextRequestId() => ++sNextRequest;

        public static void Op(JsonValue op) => WearableNative.Op(op);

        public static JsonValue NewOp(string name) => JsonValue.Object().Set("op", name);

        public static JsonValue Ids(IEnumerable<LLUUID> ids)
        {
            JsonValue a = JsonValue.Array();
            if (ids != null) foreach (LLUUID id in ids) a.Add(JsonValue.String(id.ToString()));
            return a;
        }
    }

    /// <summary>
    /// The library state the outfit port reads (the "self_state" event; sent when it changes and on op
    /// "self_state"). The values are the native side's: gAgentAvatarp (isAgentAvatarValid, isFullyLoaded,
    /// isEditingAppearance, mLastUpdateReceived/RequestCOFVersion, getSex, getHasMissingParts), gAgent's region
    /// (getCentralBakeVersion, bakesOnMeshEnabled, the UpdateAvatarAppearance / IncrementCOFVersion caps), the grid
    /// (isInSecondLife), AISAPI::isAvailable, LLInventoryModelBackgroundFetch::folderFetchActive,
    /// gAssetStorage->getNumPendingUploads, LLGestureMgr's active gestures, gAgent.isFirstLogin and the settings the
    /// port reads. Absent fields read as Firestorm's defaults.
    /// </summary>
    public static class OutfitAgentState
    {
        public static JsonValue Root { get; private set; } = JsonValue.Object();
        private static readonly HashSet<LLUUID> sActiveGestures = new HashSet<LLUUID>();

        internal static void Apply(JsonValue ev)
        {
            Root = ev;
            sActiveGestures.Clear();
            foreach (JsonValue g in ev["active_gestures"].Items) sActiveGestures.Add(g.AsUUID());
        }

        internal static void Reset()
        {
            Root = JsonValue.Object();
            sActiveGestures.Clear();
        }

        private static bool B(string key, bool fallback = false) => Root.Has(key) ? Root[key].AsBool() : fallback;
        private static int I(string key, int fallback = 0) => Root.Has(key) ? Root[key].AsInt() : fallback;

        /// <summary>isAgentAvatarValid().</summary>
        public static bool isAgentAvatarValid => B("avatar_valid");
        /// <summary>gAgentAvatarp->isFullyLoaded().</summary>
        public static bool isFullyLoaded => B("fully_loaded");
        /// <summary>gAgentAvatarp->isEditingAppearance().</summary>
        public static bool isEditingAppearance => B("editing_appearance");
        /// <summary>gAgentAvatarp->getHasMissingParts().</summary>
        public static bool hasMissingParts => B("has_missing_parts");
        /// <summary>gAgentAvatarp->getSex() (LLCharacter ESex: 1 female, 2 male, 3 both).</summary>
        public static int sex => I("sex", 1);
        /// <summary>gAgentAvatarp->mLastUpdateReceivedCOFVersion.</summary>
        public static int lastUpdateReceivedCOFVersion => I("last_rcv_cof_version", -1);
        /// <summary>gAgentAvatarp->mLastUpdateRequestCOFVersion.</summary>
        public static int lastUpdateRequestCOFVersion => I("last_req_cof_version", -1);
        /// <summary>gAgentAvatarp->canAttachMoreObjects(n): the free attachment slots (-1 unknown = allow).</summary>
        public static bool canAttachMoreObjects(int n)
        {
            // API 72: the "attachments" snapshot's max_attachments against its object count
            int max = maxAttachments;
            if (max <= 0) return true;
            return AttachmentSnapshot.Objects.Count + n <= max;
        }

        /// <summary>LLVOAvatarSelf::getMaxAttachments() (0 unknown).</summary>
        public static int maxAttachments => I("max_attachments");

        /// <summary>gAgent.getRegion() != NULL.</summary>
        public static bool hasRegion => B("has_region");
        /// <summary>gAgent.getRegion()->getCentralBakeVersion().</summary>
        public static int centralBakeVersion => I("central_bake_version");
        /// <summary>gAgent.getRegion()->bakesOnMeshEnabled().</summary>
        public static bool bakesOnMeshEnabled => B("bakes_on_mesh", true);
        /// <summary>The region has the UpdateAvatarAppearance capability.</summary>
        public static bool hasAppearanceCap => B("cap_update_avatar_appearance");
        /// <summary>The region has the IncrementCOFVersion capability.</summary>
        public static bool hasIncrementCofCap => B("cap_increment_cof_version");
        /// <summary>LLGridManager::isInSecondLife().</summary>
        public static bool isInSecondLife => B("in_second_life", true);
        /// <summary>AISAPI::isAvailable().</summary>
        public static bool aisAvailable => B("ais_available", true);
        /// <summary>LLInventoryModelBackgroundFetch::folderFetchActive().</summary>
        public static bool folderFetchActive => B("folder_fetch_active");
        /// <summary>gInventory.hasPosiblyBrockenLinks().</summary>
        public static bool hasPossiblyBrokenLinks => B("possibly_broken_links");
        /// <summary>gAssetStorage->getNumPendingUploads().</summary>
        public static int numPendingUploads => I("pending_uploads");
        /// <summary>gAgent.isFirstLogin().</summary>
        public static bool isFirstLogin => B("first_login");
        /// <summary>gAgentCamera.cameraCustomizeAvatar().</summary>
        public static bool cameraCustomizeAvatar => B("camera_customize_avatar");
        /// <summary>LLStartUp::getStartupState() > STATE_WEARABLES_WAIT.</summary>
        public static bool pastWearablesWait => B("past_wearables_wait", true);
        /// <summary>LLGestureMgr::instance().isGestureActive(item_id).</summary>
        public static bool isGestureActive(LLUUID item_id) => sActiveGestures.Contains(item_id);

        // gSavedSettings / LLFloaterPerms values (Firestorm's defaults when the library does not send them)
        private static JsonValue Setting(string name) => Root["settings"][name];
        private static bool HasSetting(string name) => Root["settings"].Has(name);
        public static float getF32(string name, float fallback) => HasSetting(name) ? (float)Setting(name).AsDouble() : fallback;
        public static int getS32(string name, int fallback) => HasSetting(name) ? Setting(name).AsInt() : fallback;
        public static uint getU32(string name, uint fallback) => HasSetting(name) ? Setting(name).AsUInt() : fallback;
        public static bool getBOOL(string name, bool fallback) => HasSetting(name) ? Setting(name).AsBool() : fallback;
        public static string getString(string name) => HasSetting(name) ? Setting(name).AsString() ?? string.Empty : string.Empty;

        /// <summary>LLFloaterPerms::getNextOwnerPerms("Wearables").</summary>
        public static uint wearablesNextOwnerPerms =>
            getU32("WearablesNextOwnerPerms", LLPermissionsFlags.PERM_MOVE | LLPermissionsFlags.PERM_TRANSFER);
        /// <summary>LLFloaterPerms::getEveryonePerms("Wearables").</summary>
        public static uint wearablesEveryonePerms => getU32("WearablesEveryonePerms", 0);
        /// <summary>LLFloaterPerms::getGroupPerms("Wearables").</summary>
        public static uint wearablesGroupPerms => getU32("WearablesGroupPerms", 0);
    }

    /// <summary>
    /// The self avatar's attachments, as the library publishes them (the "attachments" event): LLVOAvatarSelf's
    /// mAttachmentPoints and each attached object (LLViewerObject::getAttachmentItemID, isTempAttachment, its local
    /// id for ObjectDetach). Firestorm's gAgentAvatarp->isWearingAttachment / getWornAttachment /
    /// findAttachmentByID read this here.
    /// </summary>
    public static class AttachmentSnapshot
    {
        public sealed class AttachedObject
        {
            public LLUUID ObjectID;
            public LLUUID ItemID;
            public int Point;
            public string PointName;
            public bool Temp;
            public uint LocalID;
            public bool Animated;
        }

        private static readonly List<AttachedObject> sObjects = new List<AttachedObject>();
        private static readonly Dictionary<int, string> sPointNames = new Dictionary<int, string>();

        public static IReadOnlyList<AttachedObject> Objects => sObjects;
        /// <summary>LLAttachmentsMgr::isAttachmentStateComplete() as the library saw it (unused by the C# port, which
        /// keeps its own LLAttachmentsMgr; kept for the panels).</summary>
        public static bool Complete { get; private set; }

        /// <summary>The attachment point names by index (LLVOAvatar::mAttachmentPoints' getName()).</summary>
        public static IReadOnlyDictionary<int, string> PointNames => sPointNames;

        internal static void Apply(JsonValue ev)
        {
            sObjects.Clear();
            foreach (JsonValue o in ev["objects"].Items)
            {
                sObjects.Add(new AttachedObject
                {
                    ObjectID = o["object_id"].AsUUID(),
                    ItemID = o["item_id"].AsUUID(),
                    Point = o["point"].AsInt(),
                    PointName = o["point_name"].AsString(),
                    Temp = o["temp"].AsBool(),
                    LocalID = o["local_id"].AsUInt(),
                    Animated = o["animated"].AsBool(),
                });
            }
            if (ev.Has("points"))
            {
                sPointNames.Clear();
                foreach (JsonValue p in ev["points"].Items) sPointNames[p["point"].AsInt()] = p["name"].AsString();
            }
            Complete = ev["complete"].AsBool();
        }

        internal static void Reset()
        {
            sObjects.Clear();
            Complete = false;
        }

        /// <summary>LLVOAvatarSelf::isWearingAttachment(inv_item_id).</summary>
        public static bool isWearingAttachment(LLUUID inv_item_id)
        {
            LLUUID base_inv_item_id = LLInventory.gInventoryLinked(inv_item_id);
            foreach (AttachedObject o in sObjects) if (o.ItemID == base_inv_item_id) return true;
            return false;
        }

        /// <summary>LLVOAvatarSelf::getWornAttachment(inv_item_id).</summary>
        public static AttachedObject getWornAttachment(LLUUID inv_item_id)
        {
            LLUUID base_inv_item_id = LLInventory.gInventoryLinked(inv_item_id);
            foreach (AttachedObject o in sObjects) if (o.ItemID == base_inv_item_id) return o;
            return null;
        }

        /// <summary>LLVOAvatar::findAttachmentByID(target_id): by object id.</summary>
        public static AttachedObject findAttachmentByID(LLUUID target_id)
        {
            foreach (AttachedObject o in sObjects) if (o.ObjectID == target_id) return o;
            return null;
        }

        /// <summary>The objects attached at a point (LLViewerJointAttachment::mAttachedObjects).</summary>
        public static List<AttachedObject> objectsAt(int point)
        {
            var list = new List<AttachedObject>();
            foreach (AttachedObject o in sObjects) if (o.Point == point) list.Add(o);
            return list;
        }
    }

    // gInventory.getLinkedItemID shorthand used by the snapshot readers
    internal static class LLInventory
    {
        internal static LLUUID gInventoryLinked(LLUUID id) =>
            CrystalFrost.Runtime.Inventory.LLInventoryModel.gInventory.getLinkedItemID(id);
    }
}
