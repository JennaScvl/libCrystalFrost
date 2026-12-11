// Part of libcrystalfrost (LGPL 2.1). llagentwearablesfetch.cpp, ported to C#: LLInitialWearablesFetch (OpenSim's
// AgentWearablesUpdate: fetch the COF, then wear it or, if empty, link the message's wearables into it) and
// LLFetchAndLinkObserver. The fetches are ops (fetch_descendents / fetch_item); "done" is the callbacks' destroy.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;

namespace CrystalFrost.Runtime.Outfits
{
    public sealed class LLInitialWearablesFetch : LLInventoryObserver
    {
        public sealed class InitialWearableData
        {
            public LLWearableType.EType mType;
            public LLUUID mItemID;
            public LLUUID mAssetID;

            public InitialWearableData(LLWearableType.EType type, LLUUID item_id, LLUUID asset_id)
            {
                mType = type;
                mItemID = item_id;
                mAssetID = asset_id;
            }
        }

        private readonly LLUUID mCOFID;
        private readonly List<InitialWearableData> mAgentInitialWearables = new List<InitialWearableData>();
        private bool mFetchReturned;
        private bool mDone;

        public LLInitialWearablesFetch(LLUUID cof_id) { mCOFID = cof_id; }

        public void add(InitialWearableData data) => mAgentInitialWearables.Add(data);

        // LLInventoryFetchDescendentsObserver::startFetch
        public void startFetch()
        {
            var cb = new LLBoostFuncInventoryCallback(null, () =>
            {
                mFetchReturned = true;
                if (isFinished()) done();
            });
            using (new LLPtr(cb))
            {
                LLViewerInventoryOps.fetch_descendents(mCOFID, false, true, false, cb);
            }
        }

        public bool isFinished() => mFetchReturned || LLInventoryModel.gInventory.isCategoryComplete(mCOFID);

        public override void changed(uint mask)
        {
            if (!mDone && isFinished()) done();
        }

        public void done()
        {
            if (mDone) return;
            mDone = true;
            // Delay processing the actual results of this so it's not handled within gInventory.notifyObservers. The
            // results will be handled in the next idle tick instead.
            LLInventoryModel.gInventory.removeObserver(this);
            LLIdleCallbacks.doOnIdleOneTime(processContents);
        }

        private void processContents()
        {
            if (!OutfitAgentState.isAgentAvatarValid) return;

            // Fetch the wearable items from the Current Outfit Folder
            var cat_array = new List<LLViewerInventoryCategory>();
            var wearable_array = new List<LLViewerInventoryItem>();
            LLInventoryModel.gInventory.collectDescendentsIf(mCOFID, cat_array, wearable_array, false, new LLFindWearables());

            LLAppearanceMgr.instance().setAttachmentInvLinkEnable(true);
            if (wearable_array.Count > 0)
            {
                LLAgentWearables.gAgentWearables.notifyLoadingStarted();
                LLAppearanceMgr.instance().updateAppearanceFromCOF();
            }
            else
            {
                // if we're constructing the COF from the wearables message, we don't have a proper outfit link
                LLAppearanceMgr.instance().setOutfitDirty(true);
                processWearablesMessage();
            }
        }

        private void processWearablesMessage()
        {
            if (mAgentInitialWearables.Count == 0)
            {
                OutfitService.LogWarning("No current outfit folder items found and no initial wearables fallback message received.");
                return;
            }

            // We have an empty current outfit folder, use the message data instead.
            var ids = new List<LLUUID>();
            foreach (InitialWearableData wearable_data in mAgentInitialWearables)
            {
                ids.Add(wearable_data.mItemID);
            }

            // Add all current attachments to the requested items as well.
            if (OutfitAgentState.isAgentAvatarValid)
            {
                foreach (AttachmentSnapshot.AttachedObject o in AttachmentSnapshot.Objects)
                {
                    if (o.ItemID.isNull()) continue;
                    ids.Add(o.ItemID);
                }
            }

            // Need to fetch the inventory items for ids, then create links to them after they arrive.
            new LLFetchAndLinkObserver(ids).startFetch();
        }
    }

    /// <summary>llagentwearablesfetch.cpp LLFetchAndLinkObserver.</summary>
    public sealed class LLFetchAndLinkObserver
    {
        private readonly List<LLUUID> mIDs;
        public LLFetchAndLinkObserver(List<LLUUID> ids) { mIDs = ids; }

        public void startFetch()
        {
            var cb = new LLBoostFuncInventoryCallback(null, done);
            using (new LLPtr(cb))
            {
                foreach (LLUUID id in mIDs)
                {
                    LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(id);
                    if (item == null || !item.isFinished()) LLViewerInventoryOps.fetch_item(id, false, cb);
                }
            }
        }

        private void done()
        {
            // Link to all fetched items in COF.
            LLInventoryCallback link_waiter = new LLUpdateAppearanceOnDestroy();
            using (new LLPtr(link_waiter))
            {
                var link_array = new List<LLInventoryObject>();
                foreach (LLUUID id in mIDs)
                {
                    LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(id);
                    if (item == null)
                    {
                        OutfitService.LogWarning("fetch failed for item " + id);
                        continue;
                    }
                    link_array.Add(item);
                }
                if (link_array.Count > 0)
                    LLViewerInventoryOps.link_inventory_array(LLAppearanceMgr.instance().getCOF(), link_array, link_waiter);
            }
        }
    }
}
