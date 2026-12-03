// Part of libcrystalfrost (LGPL 2.1). Stands in for the two asset services LLKeyframeMotion uses: the local asset cache

using System.Collections.Generic;

namespace CrystalFrost.Runtime.Character
{
    public static class LLAnimationAssetStore
    {
        private static readonly Dictionary<LLUUID, byte[]> sAssets = new Dictionary<LLUUID, byte[]>();
        private static readonly Dictionary<LLUUID, List<LLUUID>> sPending = new Dictionary<LLUUID, List<LLUUID>>();

        public static void supplyAsset(LLUUID asset_id, byte[] data)
        {
            sAssets[asset_id] = data;
            deliver(asset_id, 0);
        }

        public static void supplyAssetFailure(LLUUID asset_id, int status = -1)
        {
            deliver(asset_id, status == 0 ? -1 : status);
        }

        public static bool getAssetBytes(LLUUID asset_id, out byte[] data) => sAssets.TryGetValue(asset_id, out data) && data != null && data.Length > 0;

        public static bool hasAsset(LLUUID asset_id) => sAssets.ContainsKey(asset_id);

        public static void removeAsset(LLUUID asset_id) => sAssets.Remove(asset_id);

        public static void clear()
        {
            sAssets.Clear();
            sPending.Clear();
        }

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
