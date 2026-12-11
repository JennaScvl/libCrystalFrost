// Part of libcrystalfrost (LGPL 2.1). LLAttachmentsMgr stays native (API 72): its request queue, the pending /
// recently-arrived link bookkeeping and the COF link creation for arrived attachments run in the library. This is
// the C# face Firestorm's callers use.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Outfits
{
    public sealed class LLAttachmentsMgr
    {
        private static readonly LLAttachmentsMgr sInstance = new LLAttachmentsMgr();
        public static LLAttachmentsMgr instance() => sInstance;

        /// <summary>LLAttachmentsMgr::addAttachmentRequest (op attach).</summary>
        public void addAttachmentRequest(LLUUID item_id, int attachment_pt, bool add, bool rlv_force = false)
        {
            JsonValue item = JsonValue.Object().Set("item_id", item_id).Set("point", attachment_pt).Set("add", add);
            if (rlv_force) item.Set("rlv_force", true);
            OutfitNative.Op(OutfitNative.NewOp("attach").Set("items", JsonValue.Array().Add(item)));
        }

        /// <summary>LLAttachmentsMgr::isAttachmentStateComplete, as the library's snapshot says.</summary>
        public bool isAttachmentStateComplete() => AttachmentSnapshot.Complete;

        /// <summary>LLVOAvatarSelf::detachAttachmentIntoInventory (op detach_into_inventory).</summary>
        public void detachAttachmentIntoInventory(LLUUID item_id)
        {
            OutfitNative.Op(OutfitNative.NewOp("detach_into_inventory").Set("item_ids", OutfitNative.Ids(new[] { item_id })));
        }
    }
}
