// Part of libcrystalfrost (LGPL 2.1). indra/llappearance/llwearabledata.{h,cpp} LLWearableData: the worn wearables per
// type (bottom to top), what can be added (MAX_CLOTHING_LAYERS, one body part / physics), and the cross-wearable
// driven parameter refresh (pullCrossWearableValues). Here it is the appearance editor's mirror of the library's
// LLAgentWearables (the wearable bridge's worn event): LLAppearanceService fills it.
// CF-CUT(LIBRARY): setUpdated (inventory observers).

using System.Collections.Generic;
using CrystalFrost.Runtime.Character;

namespace CrystalFrost.Runtime.Appearance
{
    public sealed class LLWearableData
    {
        /// <summary>llwearabledata.h MAX_CLOTHING_LAYERS.</summary>
        public const int MAX_CLOTHING_LAYERS = 60;

        private readonly Dictionary<LLWearableType.EType, List<LLWearable>> mWearableDatas = new Dictionary<LLWearableType.EType, List<LLWearable>>();
        private LLAvatarAppearanceSelf mAvatarAppearance;

        public void setAvatarAppearance(LLAvatarAppearanceSelf appearance) => mAvatarAppearance = appearance;

        public LLWearable getWearable(LLWearableType.EType type, int index)
        {
            if (!mWearableDatas.TryGetValue(type, out List<LLWearable> wearable_vec))
            {
                return null;
            }
            if (index < 0 || index >= wearable_vec.Count)
            {
                return null;
            }
            return wearable_vec[index];
        }

        public void setWearable(LLWearableType.EType type, int index, LLWearable wearable)
        {
            LLWearable old_wearable = getWearable(type, index);
            if (old_wearable == null)
            {
                pushWearable(type, wearable);
                return;
            }

            if (!mWearableDatas.TryGetValue(type, out List<LLWearable> wearable_vec))
            {
                // LL_WARNS "invalid type"
                return;
            }

            if (index >= wearable_vec.Count)
            {
                // LL_WARNS "invalid index"
            }
            else
            {
                wearable_vec[index] = wearable;
                const bool removed = false;
                wearableUpdated(wearable, removed);
            }
        }

        public void pushWearable(LLWearableType.EType type, LLWearable wearable, bool trigger_updated = true)
        {
            if (wearable == null)
            {
                // no null wearables please!
                // LL_WARNS "Null wearable sent for type"
                // <FS:Ansariel> Prevent adding null wearables
                return;
            }
            if (canAddWearable(type))
            {
                // [RLVa:KB] - Checked: 2010-06-08 (RLVa-1.2.0)
                // Don't add the same wearable twice
                if (!getWearableIndex(wearable, out _))
                {
                    if (!mWearableDatas.TryGetValue(type, out List<LLWearable> list))
                    {
                        mWearableDatas[type] = list = new List<LLWearable>();
                    }
                    list.Add(wearable);
                }
                // else: llassert(false); // pushWearable() on an already added wearable is a bug *somewhere*
                // [/RLVa:KB]
                if (trigger_updated)
                {
                    const bool removed = false;
                    wearableUpdated(wearable, removed);
                }
            }
        }

        public void wearableUpdated(LLWearable wearable, bool removed)
        {
            // CF-CUT(LIBRARY): wearable->setUpdated();
            // FIXME DRANO avoid updating params via wearables when rendering server-baked appearance.
            if (!removed)
            {
                pullCrossWearableValues(wearable.getType());
            }
        }

        public void eraseWearable(LLWearable wearable)
        {
            if (wearable == null)
            {
                return;
            }
            LLWearableType.EType type = wearable.getType();
            if (getWearableIndex(wearable, out int index))
            {
                eraseWearable(type, index);
            }
        }

        public void eraseWearable(LLWearableType.EType type, int index)
        {
            LLWearable wearable = getWearable(type, index);
            if (wearable != null)
            {
                mWearableDatas[type].RemoveAt(index);
                const bool removed = true;
                wearableUpdated(wearable, removed);
            }
        }

        public void clearWearableType(LLWearableType.EType type)
        {
            if (mWearableDatas.TryGetValue(type, out List<LLWearable> wearable_vec))
            {
                wearable_vec.Clear();
            }
        }

        /// <summary>Every type's list cleared (the worn event replaces them).</summary>
        public void clearAll() => mWearableDatas.Clear();

        public bool swapWearables(LLWearableType.EType type, int index_a, int index_b)
        {
            if (!mWearableDatas.TryGetValue(type, out List<LLWearable> wearable_vec))
            {
                return false;
            }
            if (0 > index_a || index_a >= wearable_vec.Count) return false;
            if (0 > index_b || index_b >= wearable_vec.Count) return false;

            LLWearable wearable = wearable_vec[index_a];
            wearable_vec[index_a] = wearable_vec[index_b];
            wearable_vec[index_b] = wearable;
            return true;
        }

        public void pullCrossWearableValues(LLWearableType.EType type)
        {
            if (mAvatarAppearance == null)
            {
                return;
            }
            // scan through all of the avatar's visual parameters
            for (int i = 0; i < mAvatarAppearance.getParamCount(); i++)
            {
                if (mAvatarAppearance.getParamAt(i) is LLDriverParam driver_param)
                {
                    // parameter is a driver parameter, have it update its cross-driven params
                    driver_param.updateCrossDrivenParams((int)type, t => getTopWearable((LLWearableType.EType)t));
                }
            }
        }

        public bool getWearableIndex(LLWearable wearable, out int index_found)
        {
            index_found = 0;
            if (wearable == null)
            {
                return false;
            }

            LLWearableType.EType type = wearable.getType();
            if (!mWearableDatas.TryGetValue(type, out List<LLWearable> wearable_vec))
            {
                // LL_WARNS "tried to get wearable index with an invalid type!"
                return false;
            }
            for (int index = 0; index < wearable_vec.Count; index++)
            {
                if (wearable_vec[index] == wearable)
                {
                    index_found = index;
                    return true;
                }
            }

            return false;
        }

        public bool isOnTop(LLWearable wearable)
        {
            if (wearable == null) return false;
            LLWearableType.EType type = wearable.getType();
            return getTopWearable(type) == wearable;
        }

        public LLWearable getTopWearable(LLWearableType.EType type)
        {
            int count = getWearableCount(type);
            if (count == 0)
            {
                return null;
            }

            return getWearable(type, count - 1);
        }

        public LLWearable getBottomWearable(LLWearableType.EType type)
        {
            if (getWearableCount(type) == 0)
            {
                return null;
            }

            return getWearable(type, 0);
        }

        public int getWearableCount(LLWearableType.EType type) =>
            mWearableDatas.TryGetValue(type, out List<LLWearable> wearable_vec) ? wearable_vec.Count : 0;

        /// <summary>getWearableCount(tex_index): the wearables of the texture's wearable type.</summary>
        public int getWearableCountForTexture(int tex_index)
        {
            LLAvatarAppearanceDictionary dictionary = mAvatarAppearance?.getDictionary();
            return dictionary != null ? getWearableCount(dictionary.getTEWearableType(tex_index)) : 0;
        }

        public int getClothingLayerCount()
        {
            int count = 0;
            for (int i = 0; i < (int)LLWearableType.EType.WT_COUNT; i++)
            {
                LLWearableType.EType type = (LLWearableType.EType)i;
                if (LLWearableType.getAssetType(type) == LLAssetTypeValues.AT_CLOTHING)
                {
                    count += getWearableCount(type);
                }
            }
            return count;
        }

        public bool canAddWearable(LLWearableType.EType type)
        {
            int a_type = LLWearableType.getAssetType(type);
            if (a_type == LLAssetTypeValues.AT_CLOTHING)
            {
                // [SL:KB] - Patch: Appearance-Misc | Checked: 2011-05-29 (Catznip-2.6)
                if (LLWearableType.EType.WT_PHYSICS == type)
                {
                    return getWearableCount(type) < 1;
                }
                // [/SL:KB]
                return getClothingLayerCount() < MAX_CLOTHING_LAYERS;
            }
            else if (a_type == LLAssetTypeValues.AT_BODYPART)
            {
                return getWearableCount(type) < 1;
            }
            else
            {
                return false;
            }
        }
    }
}
