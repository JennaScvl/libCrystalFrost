// libcrystalfrost - Firestorm's inventory enums with their exact values: LLAssetType::EType (llcommon/llassettype.h),
// LLInventoryType::EType (llinventory/llinventorytype.h), LLFolderType::EType (llinventory/llfoldertype.h), the
// permission bits (llpermissionsflags.h), LLInventoryItemFlags (llinventory.h) and LLSaleInfo::EForSale.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
namespace CrystalFrost.Runtime.Inventory
{
    public static class LLAssetType
    {
        public enum EType
        {
            AT_TEXTURE = 0,
            AT_SOUND = 1,
            AT_CALLINGCARD = 2,
            AT_LANDMARK = 3,
            AT_SCRIPT = 4,
            AT_CLOTHING = 5,
            AT_OBJECT = 6,
            AT_NOTECARD = 7,
            AT_CATEGORY = 8,
            AT_LSL_TEXT = 10,
            AT_LSL_BYTECODE = 11,
            AT_TEXTURE_TGA = 12,
            AT_BODYPART = 13,
            AT_SOUND_WAV = 17,
            AT_IMAGE_TGA = 18,
            AT_IMAGE_JPEG = 19,
            AT_ANIMATION = 20,
            AT_GESTURE = 21,
            AT_SIMSTATE = 22,
            AT_LINK = 24,
            AT_LINK_FOLDER = 25,
            AT_MARKETPLACE_FOLDER = 26,
            AT_WIDGET = 40,
            AT_PERSON = 45,
            AT_MESH = 49,
            AT_RESERVED_1 = 50,
            AT_RESERVED_2 = 51,
            AT_RESERVED_3 = 52,
            AT_RESERVED_4 = 53,
            AT_RESERVED_5 = 54,
            AT_RESERVED_6 = 55,
            AT_SETTINGS = 56,
            AT_MATERIAL = 57,
            AT_GLTF = 58,
            AT_GLTF_BIN = 59,
            AT_COUNT = 60,
            AT_UNKNOWN = 255,
            AT_NONE = -1,
        }

        public static bool lookupIsLinkType(EType asset_type) =>
            asset_type == EType.AT_LINK || asset_type == EType.AT_LINK_FOLDER;
    }

    public static class LLInventoryType
    {
        public enum EType
        {
            IT_TEXTURE = 0,
            IT_SOUND = 1,
            IT_CALLINGCARD = 2,
            IT_LANDMARK = 3,
            IT_OBJECT = 6,
            IT_NOTECARD = 7,
            IT_CATEGORY = 8,
            IT_ROOT_CATEGORY = 9,
            IT_LSL = 10,
            IT_SNAPSHOT = 15,
            IT_ATTACHMENT = 17,
            IT_WEARABLE = 18,
            IT_ANIMATION = 19,
            IT_GESTURE = 20,
            IT_MESH = 22,
            IT_WIDGET = 23,
            IT_PERSON = 24,
            IT_SETTINGS = 25,
            IT_MATERIAL = 26,
            IT_GLTF = 27,
            IT_GLTF_BIN = 28,
            IT_COUNT = 29,
            IT_UNKNOWN = 255,
            IT_NONE = -1,
        }
    }

    public static class LLFolderType
    {
        public enum EType
        {
            FT_TEXTURE = 0,
            FT_SOUND = 1,
            FT_CALLINGCARD = 2,
            FT_LANDMARK = 3,
            FT_CLOTHING = 5,
            FT_OBJECT = 6,
            FT_NOTECARD = 7,
            FT_ROOT_INVENTORY = 8,
            FT_LSL_TEXT = 10,
            FT_BODYPART = 13,
            FT_TRASH = 14,
            FT_SNAPSHOT_CATEGORY = 15,
            FT_LOST_AND_FOUND = 16,
            FT_ANIMATION = 20,
            FT_GESTURE = 21,
            FT_FAVORITE = 23,
            FT_ENSEMBLE_START = 26,
            FT_ENSEMBLE_END = 45,
            FT_CURRENT_OUTFIT = 46,
            FT_OUTFIT = 47,
            FT_MY_OUTFITS = 48,
            FT_MESH = 49,
            FT_INBOX = 50,
            FT_OUTBOX = 51,
            FT_BASIC_ROOT = 52,
            FT_MARKETPLACE_LISTINGS = 53,
            FT_MARKETPLACE_STOCK = 54,
            FT_MARKETPLACE_VERSION = 55,
            FT_SETTINGS = 56,
            FT_MATERIAL = 57,
            FT_FIRESTORM = 58,
            FT_PHOENIX = 59,
            FT_RLV = 60,
            FT_MY_SUITCASE = 100,
            FT_COUNT = 101,
            FT_NONE = -1,
        }

        // LLFolderType::lookupIsProtectedType: the dictionary's mIsProtected (types not in it: true)
        public static bool lookupIsProtectedType(EType folder_type)
        {
            switch (folder_type)
            {
                case EType.FT_OUTFIT:
                case EType.FT_OUTBOX:
                case EType.FT_MARKETPLACE_LISTINGS:
                case EType.FT_MARKETPLACE_STOCK:
                case EType.FT_MARKETPLACE_VERSION:
                case EType.FT_NONE:
                    return false;
                default:
                    return true;
            }
        }
    }

    public static class LLPermissionsFlags
    {
        public const uint PERM_TRANSFER = 1u << 13;
        public const uint PERM_MODIFY = 1u << 14;
        public const uint PERM_COPY = 1u << 15;
        public const uint PERM_EXPORT = 1u << 16;
        public const uint PERM_MOVE = 1u << 19;
        public const uint PERM_NONE = 0u;
        public const uint PERM_ALL = 0x7FFFFFFFu;
        public const uint PERM_ITEM_UNRESTRICTED = PERM_MODIFY | PERM_COPY | PERM_TRANSFER;
    }

    public static class LLInventoryItemFlags
    {
        public const uint II_FLAGS_NONE = 0;
        public const uint II_FLAGS_SUBTYPE_MASK = 0x000000ff;
        public const uint II_FLAGS_LANDMARK_VISITED = 1;
        public const uint II_FLAGS_OBJECT_SLAM_PERM = 0x100;
        public const uint II_FLAGS_OBJECT_SLAM_SALE = 0x1000;
        public const uint II_FLAGS_OBJECT_PERM_OVERWRITE_BASE = 0x010000;
        public const uint II_FLAGS_OBJECT_PERM_OVERWRITE_OWNER = 0x020000;
        public const uint II_FLAGS_OBJECT_PERM_OVERWRITE_GROUP = 0x040000;
        public const uint II_FLAGS_OBJECT_PERM_OVERWRITE_EVERYONE = 0x080000;
        public const uint II_FLAGS_OBJECT_PERM_OVERWRITE_NEXT_OWNER = 0x100000;
        public const uint II_FLAGS_OBJECT_HAS_MULTIPLE_ITEMS = 0x200000;
        public const uint II_FLAGS_SHARED_SINGLE_REFERENCE = 0x40000000;
    }
}
