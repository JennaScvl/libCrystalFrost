// Part of libcrystalfrost (LGPL 2.1). indra/llappearance/llwearabletype.{h,cpp} LLWearableType: the wearable types,
// their names, default new names, asset types, inventory icons and the camera-switch / multi-wear flags, in
// LLWearableDictionary's order (Firestorm's, with the Catznip WT_PHYSICS entry: no multi-wear).
//
// CF-DEVIATION: getTypeLabel is the type name with its first letter capitalized (Firestorm translates the name through
// LLTranslationBridge, strings.xml "shape" -> "Shape" ...); getIconName returns LLInventoryIcon's image name for the
// LLInventoryType::EIconName (llinventoryicon.cpp) instead of the enum.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Appearance
{
    /// <summary>llassettype.h LLAssetType::EType values the wearables use.</summary>
    public static class LLAssetTypeValues
    {
        public const int AT_NONE = -1;
        public const int AT_TEXTURE = 0;
        public const int AT_CLOTHING = 5;
        public const int AT_BODYPART = 13;
    }

    public static class LLWearableType
    {
        public enum EType
        {
            WT_SHAPE = 0,
            WT_SKIN = 1,
            WT_HAIR = 2,
            WT_EYES = 3,
            WT_SHIRT = 4,
            WT_PANTS = 5,
            WT_SHOES = 6,
            WT_SOCKS = 7,
            WT_JACKET = 8,
            WT_GLOVES = 9,
            WT_UNDERSHIRT = 10,
            WT_UNDERPANTS = 11,
            WT_SKIRT = 12,
            WT_ALPHA = 13,
            WT_TATTOO = 14,
            WT_PHYSICS = 15,
            WT_UNIVERSAL = 16,
            WT_COUNT = 17,

            WT_INVALID = 255,
            WT_NONE = -1,
        }

        /// <summary>llinventorydefines.h LLInventoryItemFlags::II_FLAGS_SUBTYPE_MASK.</summary>
        public const uint II_FLAGS_SUBTYPE_MASK = 0x000000FF;

        /// <summary>LLWearableDictionary's WearableEntry.</summary>
        public sealed class WearableEntry
        {
            public readonly string mName;
            public readonly string mLabel;
            public readonly string mDefaultNewName;
            public readonly int mAssetType;
            public readonly string mIconName;
            public readonly bool mDisableCameraSwitch;
            public readonly bool mAllowMultiwear;

            public WearableEntry(string name, string default_new_name, int asset_type, string icon_name,
                                 bool disable_camera_switch, bool allow_multiwear)
            {
                mName = name;
                mLabel = name.Length > 0 ? char.ToUpperInvariant(name[0]) + name.Substring(1) : name;
                mDefaultNewName = default_new_name;
                mAssetType = asset_type;
                mIconName = icon_name;
                mDisableCameraSwitch = disable_camera_switch;
                mAllowMultiwear = allow_multiwear;
            }
        }

        private static readonly Dictionary<EType, WearableEntry> sDictionary = new Dictionary<EType, WearableEntry>
        {
            { EType.WT_SHAPE,      new WearableEntry("shape",      "New Shape",      LLAssetTypeValues.AT_BODYPART, "Inv_BodyShape",  false, false) },
            { EType.WT_SKIN,       new WearableEntry("skin",       "New Skin",       LLAssetTypeValues.AT_BODYPART, "Inv_Skin",       false, false) },
            { EType.WT_HAIR,       new WearableEntry("hair",       "New Hair",       LLAssetTypeValues.AT_BODYPART, "Inv_Hair",       false, false) },
            { EType.WT_EYES,       new WearableEntry("eyes",       "New Eyes",       LLAssetTypeValues.AT_BODYPART, "Inv_Eye",        false, false) },
            { EType.WT_SHIRT,      new WearableEntry("shirt",      "New Shirt",      LLAssetTypeValues.AT_CLOTHING, "Inv_Shirt",      false, true) },
            { EType.WT_PANTS,      new WearableEntry("pants",      "New Pants",      LLAssetTypeValues.AT_CLOTHING, "Inv_Pants",      false, true) },
            { EType.WT_SHOES,      new WearableEntry("shoes",      "New Shoes",      LLAssetTypeValues.AT_CLOTHING, "Inv_Shoe",       false, true) },
            { EType.WT_SOCKS,      new WearableEntry("socks",      "New Socks",      LLAssetTypeValues.AT_CLOTHING, "Inv_Socks",      false, true) },
            { EType.WT_JACKET,     new WearableEntry("jacket",     "New Jacket",     LLAssetTypeValues.AT_CLOTHING, "Inv_Jacket",     false, true) },
            { EType.WT_GLOVES,     new WearableEntry("gloves",     "New Gloves",     LLAssetTypeValues.AT_CLOTHING, "Inv_Gloves",     false, true) },
            { EType.WT_UNDERSHIRT, new WearableEntry("undershirt", "New Undershirt", LLAssetTypeValues.AT_CLOTHING, "Inv_Undershirt", false, true) },
            { EType.WT_UNDERPANTS, new WearableEntry("underpants", "New Underpants", LLAssetTypeValues.AT_CLOTHING, "Inv_Underpants", false, true) },
            { EType.WT_SKIRT,      new WearableEntry("skirt",      "New Skirt",      LLAssetTypeValues.AT_CLOTHING, "Inv_Skirt",      false, true) },
            { EType.WT_ALPHA,      new WearableEntry("alpha",      "New Alpha",      LLAssetTypeValues.AT_CLOTHING, "Inv_Alpha",      false, true) },
            { EType.WT_TATTOO,     new WearableEntry("tattoo",     "New Tattoo",     LLAssetTypeValues.AT_CLOTHING, "Inv_Tattoo",     false, true) },
            { EType.WT_UNIVERSAL,  new WearableEntry("universal",  "New Universal",  LLAssetTypeValues.AT_CLOTHING, "Inv_Universal",  false, true) },
            // [SL:KB] - Patch: Appearance-Misc | Checked: 2011-05-29 (Catznip-2.6)
            { EType.WT_PHYSICS,    new WearableEntry("physics",    "New Physics",    LLAssetTypeValues.AT_CLOTHING, "Inv_Physics",    true,  false) },
            // [/SL:KB]
            { EType.WT_INVALID,    new WearableEntry("invalid",    "Invalid Wearable", LLAssetTypeValues.AT_NONE,   "Inv_Unknown",    false, false) },
            { EType.WT_NONE,       new WearableEntry("none",       "Invalid Wearable", LLAssetTypeValues.AT_NONE,   "NONE",           false, false) },
        };

        private static WearableEntry lookup(EType type) => sDictionary.TryGetValue(type, out WearableEntry entry) ? entry : null;

        /// <summary>typeNameToType: the dictionary's lookup by name (notFound() = WT_INVALID).</summary>
        public static EType typeNameToType(string type_name)
        {
            foreach (KeyValuePair<EType, WearableEntry> entry in sDictionary)
            {
                if (entry.Value.mName == type_name)
                {
                    return entry.Key;
                }
            }
            return EType.WT_INVALID;
        }

        public static string getTypeName(EType type) => (lookup(type) ?? lookup(EType.WT_INVALID)).mName;
        public static string getTypeDefaultNewName(EType type) => (lookup(type) ?? lookup(EType.WT_INVALID)).mDefaultNewName;
        public static string getTypeLabel(EType type) => (lookup(type) ?? lookup(EType.WT_INVALID)).mLabel;
        public static int getAssetType(EType type) => (lookup(type) ?? lookup(EType.WT_INVALID)).mAssetType;
        public static string getIconName(EType type) => (lookup(type) ?? lookup(EType.WT_INVALID)).mIconName;
        public static bool getDisableCameraSwitch(EType type) => lookup(type)?.mDisableCameraSwitch ?? false;
        public static bool getAllowMultiwear(EType type) => lookup(type)?.mAllowMultiwear ?? false;

        /// <summary>inventoryFlagsToWearableType(flags): the inventory item flags' subtype.</summary>
        public static EType inventoryFlagsToWearableType(uint flags) => (EType)(flags & II_FLAGS_SUBTYPE_MASK);

        /// <summary>A valid wearable type (0 .. WT_COUNT - 1).</summary>
        public static bool isValid(EType type) => type >= EType.WT_SHAPE && type < EType.WT_COUNT;
    }
}
