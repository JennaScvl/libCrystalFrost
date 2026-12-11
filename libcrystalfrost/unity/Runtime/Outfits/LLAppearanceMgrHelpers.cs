// Part of libcrystalfrost (LGPL 2.1). The helper classes of llappearancemgr.cpp, ported to C#:
// LLCallAfterInventoryBatchMgr / LLCallAfterInventoryCopyMgr, LLWearCategoryAfterCopy, LLTrackPhaseWrapper,
// LLUpdateAppearanceOnDestroy, LLUpdateAppearanceAndEditWearableOnDestroy, LLRequestServerAppearanceUpdateOnDestroy,
// LLBrokenLinkObserver, LLFoundData and LLWearableHoldingPattern (with recovered_item_cb / recovered_item_link_cb).
//
// Firestorm's LLPointer<LLInventoryCallback> destructor semantics are the callback's reference count
// (LLInventoryCallback.hold / release, see LLViewerInventory.cs): each op holds one, and the code that creates a
// callback holds one for its own scope (LLPtr below), so the destroy runs where Firestorm's destructor would.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;

namespace CrystalFrost.Runtime.Outfits
{
    /// <summary>
    /// A Firestorm local LLPointer&lt;LLInventoryCallback&gt;: holds the callback for a using scope and releases it at
    /// the end (the callback's destroy runs then if no op took a reference).
    /// </summary>
    public struct LLPtr : IDisposable
    {
        private readonly LLInventoryCallback mCb;
        public LLPtr(LLInventoryCallback cb) { mCb = cb; mCb?.hold(); }
        public void Dispose() => mCb?.release();
    }

    /// <summary>llappearancemgr.cpp LLCallAfterInventoryBatchMgr (an LLEventTimer with a 5 s period).</summary>
    public abstract class LLCallAfterInventoryBatchMgr
    {
        // We want this to be much lower (e.g. 15.0 is usually fine), bumping up for now until we can diagnose some
        // cases of very slow response to requests.
        public const float DEFAULT_RETRY_AFTER_INTERVAL = 300.0f;
        // Given the current back-end problems, retrying is causing too many duplicate items.
        public const int DEFAULT_MAX_RETRIES = 0;

        protected string mTrackingPhase;
        protected readonly Dictionary<LLUUID, LLTimer> mWaitTimes = new Dictionary<LLUUID, LLTimer>();
        protected readonly Dictionary<LLUUID, int> mRetryCounts = new Dictionary<LLUUID, int>();
        protected LLUUID mDstCatID;
        protected Action mOnCompletionFunc;
        protected Action mOnFailureFunc;
        protected float mRetryAfter;
        protected int mMaxRetries;
        protected int mPendingRequests;
        protected int mFailCount;
        protected int mRetryCount;
        protected bool mCompletionOrFailureCalled;

        protected LLCallAfterInventoryBatchMgr(LLUUID dst_cat_id, string phase_name, Action on_completion_func,
                                               Action on_failure_func = null,
                                               float retry_after = DEFAULT_RETRY_AFTER_INTERVAL,
                                               int max_retries = DEFAULT_MAX_RETRIES)
        {
            mDstCatID = dst_cat_id;
            mTrackingPhase = phase_name;
            mOnCompletionFunc = on_completion_func ?? (() => { });
            mOnFailureFunc = on_failure_func ?? (() => { });
            mRetryAfter = retry_after;
            mMaxRetries = max_retries;
            // LLEventTimer(5.0): tick() every 5 seconds until it returns true
            float period = 5.0f;
            double next = LLTimer.Now + period;
            LLIdleCallbacks.doOnIdleRepeating(() =>
            {
                if (LLTimer.Now < next) return false;
                next = LLTimer.Now + period;
                return tick();
            });
        }

        public void addItems(List<LLViewerInventoryItem> src_items)
        {
            foreach (LLViewerInventoryItem item in src_items)
            {
                addItem(item.getUUID());
            }
        }

        // Request or re-request operation for specified item.
        public void addItem(LLUUID item_id)
        {
            if (!requestOperation(item_id))
            {
                return;
            }

            mPendingRequests++;
            // On a re-request, this will reset the timer.
            mWaitTimes[item_id] = new LLTimer();
            if (!mRetryCounts.ContainsKey(item_id))
            {
                mRetryCounts[item_id] = 0;
            }
            else
            {
                mRetryCounts[item_id]++;
            }
        }

        public abstract bool requestOperation(LLUUID item_id);

        public void onOp(LLUUID src_id, LLUUID dst_id, LLTimer timestamp)
        {
            // CF-CUT(DEBUG): InventoryDebugSimulateLateOpRate
            mPendingRequests--;
            if (!mWaitTimes.ContainsKey(src_id))
            {
                // No longer waiting for this item - either serviced already or gave up after too many retries.
                OutfitService.LogWarning("duplicate or late operation, src_id " + src_id + " dst_id " + dst_id);
            }
            mWaitTimes.Remove(src_id);
            if (mWaitTimes.Count == 0 && !mCompletionOrFailureCalled)
            {
                onCompletionOrFailure();
            }
        }

        public void onCompletionOrFailure()
        {
            mCompletionOrFailureCalled = true;

            // Will never call onCompletion() if any item has been flagged as a failure - otherwise could wind up with
            // corrupted outfit, involuntary nudity, etc.
            if (mFailCount == 0)
            {
                mOnCompletionFunc();
            }
            else
            {
                mOnFailureFunc();
            }
        }

        // Will be deleted after returning true - only safe to do this if all callbacks have fired.
        public bool tick()
        {
            bool all_done = (mPendingRequests == 0);

            if (mWaitTimes.Count > 0)
            {
                OutfitService.LogWarning("still waiting on " + mWaitTimes.Count + " items");
                foreach (KeyValuePair<LLUUID, LLTimer> entry in new List<KeyValuePair<LLUUID, LLTimer>>(mWaitTimes))
                {
                    float time_waited = entry.Value.getElapsedTimeF32();
                    mRetryCounts.TryGetValue(entry.Key, out int retries);
                    if (time_waited > mRetryAfter)
                    {
                        if (retries < mMaxRetries)
                        {
                            mRetryCount++;
                            addItem(entry.Key);
                        }
                        else
                        {
                            OutfitService.LogWarning("Giving up on " + entry.Key + " after too many retries");
                            mWaitTimes.Remove(entry.Key);
                            mFailCount++;
                        }
                    }
                    if (mWaitTimes.Count == 0)
                    {
                        onCompletionOrFailure();
                    }
                }
            }
            return all_done;
        }
    }

    /// <summary>llappearancemgr.cpp LLCallAfterInventoryCopyMgr.</summary>
    public sealed class LLCallAfterInventoryCopyMgr : LLCallAfterInventoryBatchMgr
    {
        private static int sInstanceCount;

        public LLCallAfterInventoryCopyMgr(List<LLViewerInventoryItem> src_items, LLUUID dst_cat_id, string phase_name,
                                           Action on_completion_func, Action on_failure_func = null,
                                           float retry_after = DEFAULT_RETRY_AFTER_INTERVAL,
                                           int max_retries = DEFAULT_MAX_RETRIES)
            : base(dst_cat_id, phase_name, () => { sInstanceCount--; on_completion_func?.Invoke(); },
                   () => { sInstanceCount--; on_failure_func?.Invoke(); }, retry_after, max_retries)
        {
            // (the destructor's sInstanceCount-- runs at completion / failure: the object is done then)
            sInstanceCount++;
            addItems(src_items);
            if (src_items.Count == 0)
            {
                // Firestorm: nothing to wait for, the timer's first tick deletes it without completing
                sInstanceCount--;
            }
        }

        public override bool requestOperation(LLUUID item_id)
        {
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(item_id);
            if (item == null) return false;
            // CF-CUT(DEBUG): InventoryDebugSimulateOpFailureRate
            var timestamp = new LLTimer();
            LLViewerInventoryOps.copy_inventory_item(item.getPermissions().getOwner(), item.getUUID(), mDstCatID,
                                                     string.Empty,
                                                     new LLBoostFuncInventoryCallback(id => onOp(item_id, id, timestamp)));
            return true;
        }

        public static int getInstanceCount() => sInstanceCount;
    }

    /// <summary>llappearancemgr.cpp LLWearCategoryAfterCopy.</summary>
    public sealed class LLWearCategoryAfterCopy : LLInventoryCallback
    {
        private readonly bool mAppend;
        public LLWearCategoryAfterCopy(bool append) { mAppend = append; }

        public override void fire(LLUUID id)
        {
            // Wear the inventory category.
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(id);
            LLAppearanceMgr.instance().wearInventoryCategoryOnAvatar(cat, mAppend);
        }
    }

    /// <summary>llappearancemgr.cpp LLTrackPhaseWrapper (the phase stats are cut).</summary>
    public sealed class LLTrackPhaseWrapper : LLInventoryCallback
    {
        private readonly LLInventoryCallback mCB;

        public LLTrackPhaseWrapper(string phase_name, LLInventoryCallback cb = null)
        {
            mCB = cb;
            mCB?.hold();
        }

        public override void fire(LLUUID id) => mCB?.fire(id);

        public override void onDestroy() => mCB?.release();
    }

    /// <summary>llappearancemgr.h LLUpdateAppearanceOnDestroy: on destroy, updateAppearanceFromCOF at the next idle.</summary>
    public sealed class LLUpdateAppearanceOnDestroy : LLInventoryCallback
    {
        private int mFireCount;
        private readonly bool mEnforceItemRestrictions;
        private readonly bool mEnforceOrdering;
        private readonly Action mPostUpdateFunc;

        public LLUpdateAppearanceOnDestroy(bool enforce_item_restrictions = true, bool enforce_ordering = true,
                                           Action post_update_func = null)
        {
            mEnforceItemRestrictions = enforce_item_restrictions;
            mEnforceOrdering = enforce_ordering;
            mPostUpdateFunc = post_update_func;
        }

        public override void fire(LLUUID inv_item)
        {
            mFireCount++;
        }

        public override void onDestroy()
        {
            if (OutfitService.IsExiting) { OutfitService.DropPost(mPostUpdateFunc); return; }
            // avoid calling an update inside coroutine
            bool force_restrictions = mEnforceItemRestrictions;
            bool enforce_ordering = mEnforceOrdering;
            Action post_update_func = mPostUpdateFunc;
            LLIdleCallbacks.doOnIdleOneTime(() =>
                LLAppearanceMgr.instance().updateAppearanceFromCOF(force_restrictions, enforce_ordering, post_update_func));
        }
    }

    /// <summary>llappearancemgr.h LLUpdateAppearanceAndEditWearableOnDestroy.</summary>
    public sealed class LLUpdateAppearanceAndEditWearableOnDestroy : LLInventoryCallback
    {
        private readonly LLUUID mItemID;
        public LLUpdateAppearanceAndEditWearableOnDestroy(LLUUID item_id) { mItemID = item_id; }
        public override void fire(LLUUID item_id) { }

        public override void onDestroy()
        {
            if (OutfitService.IsExiting) return;
            LLUUID item_id = mItemID;
            LLAppearanceMgr.instance().updateAppearanceFromCOF(true, true,
                () => LLAppearanceMgr.edit_wearable_and_customize_avatar(item_id));
        }
    }

    /// <summary>llappearancemgr.h LLRequestServerAppearanceUpdateOnDestroy.</summary>
    public sealed class LLRequestServerAppearanceUpdateOnDestroy : LLInventoryCallback
    {
        public override void fire(LLUUID item_id) { }

        public override void onDestroy()
        {
            if (!OutfitService.IsExiting)
            {
                LLAppearanceMgr.instance().requestServerAppearanceUpdate();
            }
        }
    }

    /// <summary>llappearancemgr.cpp LLBrokenLinkObserver: waits for the regenerated link, then updates.</summary>
    internal sealed class LLBrokenLinkObserver : LLInventoryObserver
    {
        public LLUUID mUUID;
        public bool mEnforceItemRestrictions;
        public bool mEnforceOrdering;
        public Action mPostUpdateFunc;

        public LLBrokenLinkObserver(LLUUID uuid, bool enforce_item_restrictions, bool enforce_ordering,
                                    Action post_update_func)
        {
            mUUID = uuid;
            mEnforceItemRestrictions = enforce_item_restrictions;
            mEnforceOrdering = enforce_ordering;
            mPostUpdateFunc = post_update_func;
        }

        public override void changed(uint mask)
        {
            if ((mask & REBUILD) != 0)
            {
                foreach (LLUUID id in LLInventoryModel.gInventory.getChangedIDs())
                {
                    if (id == mUUID)
                    {
                        // Might not be processed yet and it is not a good idea to update appearance here, postpone.
                        LLIdleCallbacks.doOnIdleOneTime(postProcess);
                        LLInventoryModel.gInventory.removeObserver(this);
                        return;
                    }
                }
            }
        }

        private void postProcess()
        {
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(mUUID);
            if (item != null && item.getIsBrokenLink())
            {
                OutfitService.LogWarning("Outfit link broken despite being regenerated");
            }
            LLAppearanceMgr.instance().updateAppearanceFromCOF(mEnforceItemRestrictions, mEnforceOrdering, mPostUpdateFunc);
        }
    }

    /// <summary>llappearancemgr.cpp LLFoundData.</summary>
    public sealed class LLFoundData
    {
        public LLUUID mItemID;
        public LLUUID mAssetID;
        public string mName;
        public LLAssetType.EType mAssetType = LLAssetType.EType.AT_NONE;
        public LLWearableType.EType mWearableType = LLWearableType.EType.WT_INVALID;
        public LLViewerWearable mWearable;
        public bool mIsReplacement;

        public LLFoundData() { }

        public LLFoundData(LLUUID item_id, LLUUID asset_id, string name, LLAssetType.EType asset_type,
                           LLWearableType.EType wearable_type, bool is_replacement = false)
        {
            mItemID = item_id;
            mAssetID = asset_id;
            mName = name;
            mAssetType = asset_type;
            mWearableType = wearable_type;
            mIsReplacement = is_replacement;
        }
    }

    /// <summary>llappearancemgr.cpp LLWearableHoldingPattern: fetches the COF's wearables, recovers missing
    /// clothing, then hands the found list to LLAppearanceMgr::updateAgentWearables.</summary>
    public sealed class LLWearableHoldingPattern
    {
        private readonly LinkedList<LLFoundData> mFoundList = new LinkedList<LLFoundData>();
        private List<LLViewerInventoryItem> mGestItems = new List<LLViewerInventoryItem>();
        private readonly HashSet<int> mTypesToRecover = new HashSet<int>();
        private readonly HashSet<int> mTypesToLink = new HashSet<int>();
        private int mResolved;
        private readonly LLTimer mWaitTime = new LLTimer();
        private bool mFired;
        private static readonly HashSet<LLWearableHoldingPattern> sActiveHoldingPatterns = new HashSet<LLWearableHoldingPattern>();
        private static int sNextIndex;
        private readonly int mIndex;
        private bool mIsMostRecent = true;
        private readonly HashSet<LLViewerWearable> mLateArrivals = new HashSet<LLViewerWearable>();
        private bool mIsAllComplete;

        public LLWearableHoldingPattern()
        {
            if (countActive() > 0)
            {
                foreach (LLWearableHoldingPattern hp in sActiveHoldingPatterns)
                {
                    hp.mIsMostRecent = false;
                }
            }
            mIndex = sNextIndex++;
            sActiveHoldingPatterns.Add(this);
        }

        // ~LLWearableHoldingPattern
        private void delete() => sActiveHoldingPatterns.Remove(this);

        public static int countActive() => sActiveHoldingPatterns.Count;
        internal static void ResetAll() => sActiveHoldingPatterns.Clear();
        public int index() => mIndex;
        public bool isMostRecent() => mIsMostRecent;
        public LinkedList<LLFoundData> getFoundList() => mFoundList;
        public void eraseTypeToLink(LLWearableType.EType type) => mTypesToLink.Remove((int)type);
        public void eraseTypeToRecover(LLWearableType.EType type) => mTypesToRecover.Remove((int)type);
        public void setGestItems(List<LLViewerInventoryItem> items) => mGestItems = new List<LLViewerInventoryItem>(items);

        // have everything we were waiting for?
        public bool isFetchCompleted() => mResolved >= mFoundList.Count;
        public bool isTimedOut() => mWaitTime.hasExpired();

        private void warnSuperseded()
        {
            OutfitService.LogWarning("HP " + mIndex + " skipping because LLWearableHolding pattern is invalid (superceded by later outfit request)");
        }

        public void checkMissingWearables()
        {
            if (!isMostRecent())
            {
                // runway why don't we actually skip here?
                warnSuperseded();
            }

            int count = (int)LLWearableType.EType.WT_COUNT;
            var found_by_type = new int[count];
            var requested_by_type = new int[count];
            foreach (LLFoundData data in mFoundList)
            {
                if ((int)data.mWearableType < count)
                    requested_by_type[(int)data.mWearableType]++;
                if (data.mWearable != null)
                    found_by_type[(int)data.mWearableType]++;
            }

            for (int type = 0; type < count; ++type)
            {
                if (requested_by_type[type] > found_by_type[type])
                {
                    OutfitService.LogWarning("got fewer wearables than requested, type " + type + ": requested " +
                                             requested_by_type[type] + ", found " + found_by_type[type]);
                }
                if (found_by_type[type] > 0)
                    continue;
                if (
                    // If at least one wearable of certain types (pants/shirt/skirt) was requested but none was found,
                    // create a default asset as a replacement. In all other cases, don't do anything.
                    (requested_by_type[type] > 0) &&
                    ((type == (int)LLWearableType.EType.WT_PANTS) || (type == (int)LLWearableType.EType.WT_SHIRT) ||
                     (type == (int)LLWearableType.EType.WT_SKIRT)))
                {
                    mTypesToRecover.Add(type);
                    mTypesToLink.Add(type);
                    recoverMissingWearable((LLWearableType.EType)type);
                    OutfitService.LogWarning("need to replace " + type);
                }
            }

            resetTime(60.0f);

            if (!pollMissingWearables())
            {
                LLIdleCallbacks.doOnIdleRepeating(pollMissingWearables);
            }
        }

        public void onAllComplete()
        {
            if (!isMostRecent())
            {
                // runway need to skip here?
                warnSuperseded();
            }

            // Activate all gestures in this folder
            if (mGestItems.Count > 0)
            {
                // LLGestureMgr::instance().activateGestures(mGestItems) - the gesture manager is the library's
                var ids = new List<LLUUID>();
                foreach (LLViewerInventoryItem item in mGestItems) ids.Add(item.getUUID());
                OutfitNative.Op(OutfitNative.NewOp("activate_gestures").Set("item_ids", OutfitNative.Ids(ids)));

                // Update the inventory item labels to reflect the fact they are active.
                LLViewerInventoryCategory catp = LLInventoryModel.gInventory.getCategory(LLAppearanceMgr.instance().getCOF());
                if (catp != null)
                {
                    // gInventory.updateCategory(catp): the mirror's labels follow the library's model
                    LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.LABEL, catp.getUUID());
                    LLInventoryModel.gInventory.notifyObservers();
                }
            }

            if (OutfitAgentState.isAgentAvatarValid)
            {
                // Update wearables.
                LLAppearanceMgr.instance().updateAgentWearables(this);
            }

            if (isFetchCompleted() && isMissingCompleted())
            {
                // Only safe to delete if all wearable callbacks and all missing wearables completed.
                delete();
            }
            else
            {
                mIsAllComplete = true;
                handleLateArrivals();
            }
        }

        public void onFetchCompletion()
        {
            if (!isMostRecent())
            {
                // runway skip here?
                warnSuperseded();
            }
            checkMissingWearables();
        }

        // Runs as an idle callback until all wearables are fetched (or we time out).
        public bool pollFetchCompletion()
        {
            if (!isMostRecent())
            {
                warnSuperseded();
                // If we were signalled to stop then we shouldn't do anything else except poll for when it's safe to
                // delete ourselves
                LLIdleCallbacks.doOnIdleRepeating(pollStopped);
                return true;
            }

            bool completed = isFetchCompleted();
            bool timed_out = isTimedOut();
            bool done = completed || timed_out;

            if (done)
            {
                mFired = true;
                if (timed_out)
                {
                    OutfitService.LogWarning("Exceeded max wait time for wearables, updating appearance based on what has arrived");
                }
                onFetchCompletion();
            }
            return done;
        }

        // recovered_item_link_cb
        private void recovered_item_link_cb(LLUUID item_id, LLWearableType.EType type, LLViewerWearable wearable)
        {
            if (!isMostRecent())
            {
                warnSuperseded();
                // If we were signalled to stop then we shouldn't do anything else except poll for when it's safe to
                // delete ourselves
                return;
            }

            eraseTypeToLink(type);
            // Add wearable to FoundData for actual wearing
            LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(item_id);
            LLViewerInventoryItem linked_item = item?.getLinkedItem();

            if (linked_item != null)
            {
                LLInventoryModel.gInventory.addChangedMask(LLInventoryObserver.LABEL, linked_item.getUUID());

                var found = new LLFoundData(linked_item.getUUID(), linked_item.getAssetUUID(), linked_item.getName(),
                                            linked_item.getType(),
                                            linked_item.isWearableType() ? (LLWearableType.EType)linked_item.getWearableType() : LLWearableType.EType.WT_INVALID,
                                            true /* is replacement */);
                found.mWearable = wearable;
                mFoundList.AddFirst(found);
            }
            else
            {
                OutfitService.LogWarning("HP " + mIndex + " inventory link not found for recovered wearable");
            }
        }

        // recovered_item_cb
        private void recovered_item_cb(LLUUID item_id, LLWearableType.EType type, LLViewerWearable wearable)
        {
            if (!isMostRecent())
            {
                warnSuperseded();
                return;
            }

            LLViewerInventoryItem itemp = LLInventoryModel.gInventory.getItem(item_id);
            wearable.setItemID(item_id);
            eraseTypeToRecover(type);
            if (itemp != null)
            {
                LLViewerInventoryOps.link_inventory_object(LLAppearanceMgr.instance().getCOF(), itemp,
                    new LLBoostFuncInventoryCallback(id => recovered_item_link_cb(id, type, wearable)));
            }
        }

        public void recoverMissingWearable(LLWearableType.EType type)
        {
            if (!isMostRecent())
            {
                warnSuperseded();
            }

            // Try to recover by replacing missing wearable with a new one.
            OutfitService.Notify("ReplacedMissingWearable");
            LLViewerWearable wearable = LLWearableList.instance().createNewWearable(type);
            if (wearable == null)
            {
                // CF: the parameter table is not here yet (cannot happen once wearables were fetched)
                mTypesToRecover.Remove((int)type);
                mTypesToLink.Remove((int)type);
                return;
            }

            // Add a new one in the lost and found folder.
            LLUUID lost_and_found_id = LLInventoryModel.gInventory.findCategoryUUIDForType(LLFolderType.EType.FT_LOST_AND_FOUND);
            LLViewerInventoryOps.create_inventory_wearable(lost_and_found_id, wearable.getTransactionID(),
                wearable.getName(), wearable.getDescription(), (LLAssetType.EType)wearable.getAssetType(),
                (int)wearable.getType(), wearable.getPermissions().mMaskNextOwner,
                new LLBoostFuncInventoryCallback(id => recovered_item_cb(id, type, wearable)));
        }

        public bool isMissingCompleted() => mTypesToLink.Count == 0 && mTypesToRecover.Count == 0;

        public bool pollStopped()
        {
            // We have to keep on polling until we're sure that all callbacks have completed or they'll cause a crash
            if (isFetchCompleted() && isMissingCompleted())
            {
                delete();
                return true;
            }
            return false;
        }

        public bool pollMissingWearables()
        {
            if (!isMostRecent())
            {
                warnSuperseded();
                LLIdleCallbacks.doOnIdleRepeating(pollStopped);
                return true;
            }

            bool timed_out = isTimedOut();
            bool missing_completed = isMissingCompleted();
            bool done = timed_out || missing_completed;

            if (done)
            {
                onAllComplete();
            }
            return done;
        }

        // Handle wearables that arrived after the timeout period expired.
        public void handleLateArrivals()
        {
            if (mLateArrivals.Count == 0)
            {
                // Nothing to process.
                return;
            }
            if (!isMostRecent())
            {
                OutfitService.LogWarning("Late arrivals not handled - outfit change no longer valid");
            }
            if (!mIsAllComplete)
            {
                OutfitService.LogWarning("Late arrivals not handled - in middle of missing wearables processing");
            }

            // Update mFoundList using late-arriving wearables.
            var replaced_types = new HashSet<LLWearableType.EType>();
            foreach (LLFoundData data in mFoundList)
            {
                foreach (LLViewerWearable wearable in mLateArrivals)
                {
                    if (wearable.getAssetID() == data.mAssetID)
                    {
                        data.mWearable = wearable;
                        replaced_types.Add(data.mWearableType);
                        break;
                    }
                }
            }

            // Remove COF links for any default wearables previously used to replace the late arrivals.
            LinkedListNode<LLFoundData> node = mFoundList.First;
            while (node != null)
            {
                LinkedListNode<LLFoundData> next = node.Next;
                LLFoundData data = node.Value;
                // If an item of this type has recently shown up, removed the corresponding replacement wearable from COF.
                if (data.mWearable != null && data.mIsReplacement && replaced_types.Contains(data.mWearableType))
                {
                    LLAppearanceMgr.instance().removeCOFItemLinks(data.mItemID);
                    mFoundList.Remove(node);
                }
                node = next;
            }

            // Clear contents of late arrivals.
            mLateArrivals.Clear();

            // Update appearance based on mFoundList
            LLAppearanceMgr.instance().updateAgentWearables(this);
        }

        public void resetTime(float timeout)
        {
            mWaitTime.reset();
            mWaitTime.setTimerExpirySec(timeout);
        }

        public void onWearableAssetFetch(LLViewerWearable wearable)
        {
            if (!isMostRecent())
            {
                warnSuperseded();
            }

            mResolved += 1;  // just counting callbacks, not successes.
            if (wearable == null)
            {
                OutfitService.LogWarning("no wearable found");
            }

            if (mFired)
            {
                OutfitService.LogWarning("called after holder fired");
                if (wearable != null)
                {
                    mLateArrivals.Add(wearable);
                    if (mIsAllComplete)
                    {
                        handleLateArrivals();
                    }
                }
                return;
            }

            if (wearable == null)
            {
                return;
            }

            uint use_count = 0;
            foreach (LLFoundData data in mFoundList)
            {
                if (wearable.getAssetID() == data.mAssetID)
                {
                    // Failing this means inventory or asset server are corrupted in a way we don't handle.
                    if ((data.mWearableType >= LLWearableType.EType.WT_COUNT) || (wearable.getType() != data.mWearableType))
                    {
                        OutfitService.LogWarning("recovered wearable but type invalid. inventory wearable type: " +
                                                 data.mWearableType + " asset wearable type: " + wearable.getType());
                        break;
                    }

                    if (use_count == 0)
                    {
                        data.mWearable = wearable;
                        use_count++;
                    }
                    else
                    {
                        LLViewerInventoryItem wearable_item = LLInventoryModel.gInventory.getItem(data.mItemID);
                        if (wearable_item != null && wearable_item.isFinished() &&
                            wearable_item.allowModifyBy(LLInventoryModel.gInventory.getAgentID()))
                        {
                            // We can't edit and do some other interactions with same asset twice, copy it
                            LLViewerWearable new_wearable = LLWearableList.instance().createCopy(wearable, wearable.getName());
                            data.mWearable = new_wearable;
                            data.mAssetID = new_wearable.getAssetID();

                            // Update existing inventory item: setAssetUUID / setTransactionID + updateServer(false).
                            // The copy's asset id is known once its upload is stored (the library makes it from the
                            // transaction id), so the item update follows the store.
                            LLUUID item_id = wearable_item.getUUID();
                            LLFoundData copy_data = data;
                            LLWearableList.instance().whenStored(new_wearable, asset_id =>
                            {
                                copy_data.mAssetID = asset_id;
                                LLViewerInventoryOps.update_inventory_item(item_id,
                                    Teleport.JsonValue.Object().Set("asset_id", asset_id)
                                                     .Set("transaction_id", new_wearable.getTransactionID()), null);
                            });

                            use_count++;
                        }
                        else
                        {
                            // Note: technically a bug, LLViewerWearable can identify only one item id at a time,
                            // yet we are tying it to multiple items here.
                            OutfitService.LogWarning("Same LLViewerWearable is used by multiple items! " + wearable.getAssetID());
                            data.mWearable = wearable;
                        }
                    }
                }
            }

            if (use_count > 1)
            {
                OutfitService.LogWarning("Copying wearable, multiple asset id uses! " + wearable.getAssetID());
                LLInventoryModel.gInventory.notifyObservers();
            }
        }
    }
}
