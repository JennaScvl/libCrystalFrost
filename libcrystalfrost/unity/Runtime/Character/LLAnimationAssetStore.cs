// Part of libcrystalfrost (LGPL 2.1). Stands in for the two asset services LLKeyframeMotion uses: the local asset cache
// (LLFileSystem(id, AT_ANIMATION): onInitialize reads an already-downloaded .anim from it) and gAssetStorage's
// getAssetData callback (LLKeyframeMotion::onLoadComplete, run once the download arrives). The library owns fetching;
// it hands the raw .anim bytes in here.

using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// Raw animation asset bytes by UUID, and the characters waiting for them.
    /// Flow (as Firestorm's): a new LLKeyframeMotion's first onInitialize looks in the keyframe cache, then here; if
    /// the bytes are absent it returns STATUS_HOLD (ASSET_NEEDS_FETCH) and the controller parks it on its loading
    /// list. The next onInitialize (LLMotionController::updateLoadingMotions, every update) calls getAssetData:
    /// the character is recorded as waiting and ICharacterHost.requestAnimationAsset asks the library. When the
    /// library calls <see cref="supplyAsset"/> (or <see cref="supplyAssetFailure"/>), onLoadComplete runs for each
    /// waiting character: the canonical motion instance deserializes (ASSET_LOADED) or fails (ASSET_FETCH_FAILED);
    /// the following updateLoadingMotions then activates it (STATUS_SUCCESS) or discards it (STATUS_FAILURE).
    /// All on the main thread.
    /// </summary>
    public static class LLAnimationAssetStore
    {
        private static readonly Dictionary<LLUUID, byte[]> sAssets = new Dictionary<LLUUID, byte[]>();
        private static readonly Dictionary<LLUUID, List<LLUUID>> sPending = new Dictionary<LLUUID, List<LLUUID>>();

        /// <summary>
        /// The library hands in an animation asset's raw bytes (the .anim file). Stored (the cache), then
        /// LLKeyframeMotion::onLoadComplete(status 0) runs for every character that requested it.
        /// </summary>
        public static void supplyAsset(LLUUID asset_id, byte[] data)
        {
            sAssets[asset_id] = data;
            deliver(asset_id, 0);
        }

        /// <summary>The library reports the asset could not be fetched: onLoadComplete(status) for every waiting character.</summary>
        public static void supplyAssetFailure(LLUUID asset_id, int status = -1)
        {
            deliver(asset_id, status == 0 ? -1 : status);
        }

        /// <summary>LLFileSystem(id, AT_ANIMATION) read: the cached bytes, if any.</summary>
        public static bool getAssetBytes(LLUUID asset_id, out byte[] data) => sAssets.TryGetValue(asset_id, out data) && data != null && data.Length > 0;

        public static bool hasAsset(LLUUID asset_id) => sAssets.ContainsKey(asset_id);

        /// <summary>Drop cached bytes (they are only needed until each motion deserializes once; the keyframe cache keeps the parsed data).</summary>
        public static void removeAsset(LLUUID asset_id) => sAssets.Remove(asset_id);

        public static void clear()
        {
            sAssets.Clear();
            sPending.Clear();
        }

        /// <summary>
        /// gAssetStorage-&gt;getAssetData(asset_id, AT_ANIMATION, onLoadComplete, character_id): wait for the bytes; if
        /// they are already here the callback runs now, else the host is asked for them.
        /// </summary>
        internal static void getAssetData(LLUUID asset_id, LLCharacter character)
        {
            LLUUID character_id = character.getID();
            if (sAssets.TryGetValue(asset_id, out byte[] data) && data != null)
            {
                LLKeyframeMotion.onLoadComplete(asset_id, character_id, 0);
                return;
            }
            if (!sPending.TryGetValue(asset_id, out List<LLUUID> waiting))
            {
                waiting = new List<LLUUID>();
                sPending[asset_id] = waiting;
            }
            waiting.Add(character_id);
            character.getHost().requestAnimationAsset(asset_id);
        }

        private static void deliver(LLUUID asset_id, int status)
        {
            if (!sPending.TryGetValue(asset_id, out List<LLUUID> waiting))
            {
                return;
            }
            sPending.Remove(asset_id);
            foreach (LLUUID character_id in waiting)
            {
                LLKeyframeMotion.onLoadComplete(asset_id, character_id, status);
            }
        }
    }
}
