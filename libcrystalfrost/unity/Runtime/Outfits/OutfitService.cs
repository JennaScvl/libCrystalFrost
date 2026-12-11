// Part of libcrystalfrost (LGPL 2.1). The outfit port's front door (API 72, client/cf_outfit_bridge.h): the library's
// outfit events (on the wearable bridge's queue, routed here by LLAppearanceService.Tick), the native callers' seam
// requests, the held native callbacks, the appearance state the library reads, and the public C# API and events.
// Main thread only.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Inventory;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Outfits
{
    /// <summary>A native LLInventoryCallback held for a seam request (callback_fire / callback_release).</summary>
    internal sealed class NativeSeamCallback : LLInventoryCallback
    {
        private readonly long mId;
        public NativeSeamCallback(long id) { mId = id; }

        public override void fire(LLUUID inv_item)
        {
            OutfitNative.Op(OutfitNative.NewOp("callback_fire").Set("cb", (double)mId).Set("id", inv_item));
        }

        public override void onDestroy()
        {
            OutfitNative.Op(OutfitNative.NewOp("callback_release").Set("cb", (double)mId));
        }

        public static LLInventoryCallback From(JsonValue req, string key = "cb")
        {
            long id = req.Has(key) ? (long)req[key].AsDouble() : 0;
            return id != 0 ? new NativeSeamCallback(id) : null;
        }
    }

    /// <summary>A notification the outfit code raises (LLNotificationsUtil::add). Respond answers it (option index).</summary>
    public sealed class OutfitNotification
    {
        public string Name;
        public IReadOnlyDictionary<string, string> Args;
        internal Action<int> Response;
        private bool mAnswered;

        /// <summary>Answers the notification (0 = the first button, as Firestorm's getSelectedOption).</summary>
        public void Respond(int option)
        {
            if (mAnswered) return;
            mAnswered = true;
            Response?.Invoke(option);
        }

        public bool WantsResponse => Response != null;
    }

    public static class OutfitService
    {
        // ---- public events --------------------------------------------------------------------------------------

        /// <summary>The C# gAgentWearables' worn list changed.</summary>
        public static event Action WornChanged;
        /// <summary>A new attachments snapshot arrived.</summary>
        public static event Action AttachmentsChanged;
        /// <summary>LLAppearanceMgr's dirty state changed.</summary>
        public static event Action<bool> OutfitDirtyChanged;
        /// <summary>A notification (no subscriber: a prompt's first option is taken, as an auto-yes).</summary>
        public static event Action<OutfitNotification> Notification;
        /// <summary>LLSidepanelAppearance::editWearable (wearable, disable_camera_switch).</summary>
        public static event Action<LLViewerWearable, bool> EditWearable;
        /// <summary>LLFloaterSidePanelContainer::showPanel("appearance", "edit_outfit").</summary>
        public static event Action ShowEditOutfit;
        /// <summary>LLSidepanelAppearance::showDefaultSubpart.</summary>
        public static event Action ShowDefaultSubpart;
        /// <summary>The library's outfit_test answer (ok, error).</summary>
        public static event Action<bool, string> OutfitTestResult;
        /// <summary>A set_worn was applied by the library (serial, wearables_loaded).</summary>
        public static event Action<long, bool> Applied;

        /// <summary>LLApp::isExiting.</summary>
        public static bool IsExiting { get; set; }

        private static readonly Queue<JsonValue> sPendingRequests = new Queue<JsonValue>();
        private static JsonValue sLastAppearanceState;

        // ---- public API (the panels / menus) -----------------------------------------------------------------------

        public static LLAppearanceMgr AppearanceMgr => LLAppearanceMgr.instance();
        public static LLAgentWearables AgentWearables => LLAgentWearables.gAgentWearables;

        public static void WearItems(IEnumerable<LLUUID> ids, bool replace = false) =>
            LLAppearanceMgr.instance().wearItemsOnAvatar(new List<LLUUID>(ids), true, replace, null);

        public static void RemoveItems(IEnumerable<LLUUID> ids) =>
            LLAppearanceMgr.instance().removeItemsFromAvatar(new List<LLUUID>(ids));

        public static void WearCategory(LLUUID cat_id, bool copy, bool append)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(cat_id);
            if (cat != null) LLAppearanceMgr.instance().wearInventoryCategory(cat, copy, append);
        }

        public static void ReplaceOutfit(LLUUID cat_id) => LLAppearanceMgr.instance().replaceCurrentOutfit(cat_id);
        public static void AddToOutfit(LLUUID cat_id) => LLAppearanceMgr.instance().addCategoryToCurrentOutfit(cat_id);
        public static void TakeOffOutfit(LLUUID cat_id) => LLAppearanceMgr.instance().takeOffOutfit(cat_id);
        public static void SaveOutfitAs(string name) => LLAppearanceMgr.instance().makeNewOutfitLinks(name);
        public static void SaveOutfit() => LLAppearanceMgr.instance().updateBaseOutfit();
        public static bool IsWorn(LLUUID item_id) => LLAppearanceMgr.get_is_item_worn(item_id);

        // ---- logging / notifications --------------------------------------------------------------------------------

        public static void LogWarning(string text) => TeleportService.Log("WARNING", "[Outfit] " + text);

        public static void Notify(string name, params string[] kv) => Notify(name, null, kv);

        public static void Notify(string name, Action<int> response, params string[] kv)
        {
            var args = new Dictionary<string, string>();
            for (int i = 0; i + 1 < kv.Length; i += 2) args[kv[i]] = kv[i + 1];
            var n = new OutfitNotification { Name = name, Args = args, Response = response };
            Action<OutfitNotification> handler = Notification;
            if (handler != null)
            {
                handler(n);
            }
            else if (response != null)
            {
                LogWarning("notification " + name + " has no window yet: its first option is taken");
                n.Respond(0);
            }
            else
            {
                LogWarning("notification " + name);
            }
        }

        // ---- raisers ------------------------------------------------------------------------------------------------

        internal static void RaiseWornChanged() => WornChanged?.Invoke();
        internal static void RaiseOutfitDirtyChanged(bool dirty) => OutfitDirtyChanged?.Invoke(dirty);
        internal static void RaiseEditWearable(LLViewerWearable w, bool disable_camera_switch) => EditWearable?.Invoke(w, disable_camera_switch);
        internal static void RaiseShowEditOutfit() => ShowEditOutfit?.Invoke();
        internal static void RaiseShowDefaultSubpart() => ShowDefaultSubpart?.Invoke();

        // ---- held posts ---------------------------------------------------------------------------------------------

        private sealed class NativePost
        {
            public long Id;
            public bool Done;
            public void Run()
            {
                if (Done) return;
                Done = true;
                OutfitNative.Op(OutfitNative.NewOp("post_update").Set("post", (double)Id).Set("run", true));
            }
        }

        private static readonly Dictionary<Action, NativePost> sPosts = new Dictionary<Action, NativePost>();

        private static Action PostFrom(JsonValue req)
        {
            long id = req.Has("post") ? (long)req["post"].AsDouble() : 0;
            if (id == 0) return null;
            var p = new NativePost { Id = id };
            Action a = null;
            a = () => { sPosts.Remove(a); p.Run(); };
            sPosts[a] = p;
            return a;
        }

        /// <summary>A post_update_func Firestorm would drop: a native one is released without running.</summary>
        internal static void DropPost(Action post)
        {
            if (post == null || !sPosts.TryGetValue(post, out NativePost p)) return;
            sPosts.Remove(post);
            if (p.Done) return;
            p.Done = true;
            OutfitNative.Op(OutfitNative.NewOp("post_update").Set("post", (double)p.Id).Set("run", false));
        }

        // ---- appearance state ---------------------------------------------------------------------------------------

        /// <summary>op appearance_state: the C# state the library's readers use (sent when it changes).</summary>
        public static void PublishAppearanceState()
        {
            LLAppearanceMgr mgr = LLAppearanceMgr.instance();
            JsonValue state = OutfitNative.NewOp("appearance_state")
                .Set("attachment_links_enabled", mgr.getAttachmentInvLinkEnable())
                .Set("outfit_dirty", mgr.isOutfitDirty())
                .Set("outfit_locked", mgr.isOutfitLocked())
                .Set("in_update", mgr.isInUpdateAppearanceFromCOF())
                .Set("doomed_temp_attachments", OutfitNative.Ids(mgr.DoomedTempAttachments))
                .Set("holding_patterns", LLWearableHoldingPattern.countActive())
                .Set("copy_operations", LLCallAfterInventoryCopyMgr.getInstanceCount());
            string text = state.ToString();
            if (sLastAppearanceState != null && sLastAppearanceState.ToString() == text) return;
            sLastAppearanceState = state;
            OutfitNative.Op(state);
        }

        // ---- the loop -----------------------------------------------------------------------------------------------

        /// <summary>Each frame (LLAppearanceService.Tick): idle callbacks, queued requests, timers.</summary>
        public static void Tick()
        {
            LLOutfitObserver.instance().ensureRegistered();
            if (LLInventoryModel.gInventory.isInventoryUsable())
            {
                while (sPendingRequests.Count > 0)
                {
                    JsonValue req = sPendingRequests.Dequeue();
                    try { handleRequest(req); }
                    catch (Exception e) { LogWarning("request " + req["what"].AsString() + " threw: " + e); }
                }
            }
            LLIdleCallbacks.Run();
            LLAppearanceMgr.instance().onIdle();
            PublishAppearanceState();
        }

        /// <summary>The wearable bridge's events LLAppearanceService does not handle.</summary>
        internal static void HandleEvent(JsonValue ev)
        {
            switch (ev["ev"].AsString())
            {
                case "request":
                    // the C# runs requests in order, after its inventory mirror's dump_done
                    if (sPendingRequests.Count == 0 && LLInventoryModel.gInventory.isInventoryUsable())
                    {
                        try { handleRequest(ev); }
                        catch (Exception e) { LogWarning("request " + ev["what"].AsString() + " threw: " + e); }
                    }
                    else
                    {
                        sPendingRequests.Enqueue(ev);
                    }
                    break;
                case "applied":
                    LLAgentWearables.gAgentWearables.LastAppliedSerial = (long)ev["serial"].AsDouble();
                    Applied?.Invoke(LLAgentWearables.gAgentWearables.LastAppliedSerial, ev["wearables_loaded"].AsBool());
                    break;
                case "attachments":
                    OutfitAgentState.Apply(ev);
                    AttachmentSnapshot.Apply(ev);
                    AttachmentsChanged?.Invoke();
                    break;
                case "self_state":
                    OutfitAgentState.Apply(ev);
                    break;
                case "rlv":
                    RlvOutfitLocks.Apply(ev);
                    break;
                case "outfit_test":
                    OutfitTestResult?.Invoke(ev["ok"].AsBool(), ev["error"].AsString());
                    break;
            }
        }

        private static List<LLUUID> uuids(JsonValue a)
        {
            var list = new List<LLUUID>();
            foreach (JsonValue v in a.Items) list.Add(v.AsUUID());
            return list;
        }

        private static List<LLViewerInventoryItem> items(JsonValue a)
        {
            var list = new List<LLViewerInventoryItem>();
            foreach (JsonValue v in a.Items)
            {
                LLViewerInventoryItem item = LLInventoryModel.gInventory.getItem(v.AsUUID());
                if (item != null) list.Add(item);
            }
            return list;
        }

        private static void handleRequest(JsonValue req)
        {
            LLAppearanceMgr mgr = LLAppearanceMgr.instance();
            LLAgentWearables aw = LLAgentWearables.gAgentWearables;
            LLInventoryCallback cb = NativeSeamCallback.From(req);
            Action post = PostFrom(req);
            using (new LLPtr(cb))
            {
                switch (req["what"].AsString())
                {
                    case "wear_items":
                        mgr.wearItemsOnAvatar(uuids(req["ids"]), req["do_update"].AsBool(), req["replace"].AsBool(), cb);
                        break;
                    case "remove_items":
                        mgr.removeItemsFromAvatar(uuids(req["ids"]), post, req["immediate_delete"].AsBool());
                        post = null;
                        break;
                    case "wear_category":
                    {
                        LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(req["id"].AsUUID());
                        if (cat != null) mgr.wearInventoryCategory(cat, req["copy"].AsBool(), req["append"].AsBool());
                        else LogWarning("wear_category: unknown folder " + req["id"].AsString());
                        break;
                    }
                    case "wear_category_final":
                        mgr.wearCategoryFinal(req["id"].AsUUID(), req["copy"].AsBool(), req["append"].AsBool());
                        break;
                    case "wear_category_on_avatar":
                        mgr.wearInventoryCategoryOnAvatar(LLInventoryModel.gInventory.getCategory(req["id"].AsUUID()), req["append"].AsBool());
                        break;
                    case "wear_outfit_by_name": mgr.wearOutfitByName(req["name"].AsString()); break;
                    case "change_outfit": mgr.changeOutfit(req["proceed"].AsBool(), req["id"].AsUUID(), req["append"].AsBool()); break;
                    case "replace_outfit": mgr.replaceCurrentOutfit(req["id"].AsUUID()); break;
                    case "add_category": mgr.addCategoryToCurrentOutfit(req["id"].AsUUID()); break;
                    case "take_off_outfit": mgr.takeOffOutfit(req["id"].AsUUID()); break;
                    case "rename_outfit": mgr.renameOutfit(req["id"].AsUUID()); break;
                    case "remove_outfit_photo": mgr.removeOutfitPhoto(req["id"].AsUUID()); break;
                    case "set_outfit_locked": mgr.setOutfitLocked(req["locked"].AsBool()); break;
                    case "update_from_cof":
                        mgr.updateAppearanceFromCOF(req["enforce_item_restrictions"].AsBool(), req["enforce_ordering"].AsBool(), post);
                        post = null;
                        break;
                    case "update_from_cof_and_edit":
                    {
                        LLUUID item_id = req["item_id"].AsUUID();
                        mgr.updateAppearanceFromCOF(true, true, () => LLAppearanceMgr.edit_wearable_and_customize_avatar(item_id));
                        break;
                    }
                    case "update_cof_category": mgr.updateCOF(req["id"].AsUUID(), req["append"].AsBool()); break;
                    case "update_cof_items":
                        mgr.updateCOF(items(req["body_items"]), items(req["wear_items"]), items(req["obj_items"]), items(req["gest_items"]),
                                      req["append"].AsBool(), req["outfit_id"].AsUUID(), cb);
                        break;
                    case "enforce_cof_item_restrictions": mgr.enforceCOFItemRestrictions(cb); break;
                    case "shallow_copy_category": mgr.shallowCopyCategory(req["src_id"].AsUUID(), req["dst_id"].AsUUID(), cb); break;
                    case "shallow_copy_category_contents": mgr.shallowCopyCategoryContents(req["src_id"].AsUUID(), req["dst_id"].AsUUID(), cb); break;
                    case "slam_category_links":
                        mgr.slamCategoryLinks(req["src_id"].AsUUID(), req["dst_id"].AsUUID(), req["include_folder_links"].AsBool(), cb);
                        break;
                    case "purge_base_outfit_link": mgr.purgeBaseOutfitLink(req["id"].AsUUID(), cb); break;
                    case "create_base_outfit_link": mgr.createBaseOutfitLink(req["id"].AsUUID(), cb); break;
                    case "add_cof_item_link": mgr.addCOFItemLink(req["id"].AsUUID(), cb, req["description"].AsString() ?? string.Empty); break;
                    case "remove_cof_item_links": mgr.removeCOFItemLinks(req["id"].AsUUID(), cb, req["immediate_delete"].AsBool()); break;
                    case "remove_cof_links_of_type": mgr.removeCOFLinksOfType((LLWearableType.EType)req["type"].AsInt(), cb); break;
                    case "remove_all_clothes": mgr.removeAllClothesFromAvatar(); break;
                    case "remove_all_attachments": mgr.removeAllAttachmentsFromAvatar(); break;
                    case "update_is_dirty": mgr.updateIsDirty(); break;
                    case "update_base_outfit": mgr.updateBaseOutfit(); break;
                    case "wear_base_outfit": mgr.wearBaseOutfit(); break;
                    case "copy_library_gestures": mgr.copyLibraryGestures(); break;
                    case "first_fully_visible": mgr.onFirstFullyVisible(); break;
                    case "update_clothing_ordering_info": mgr.updateClothingOrderingInfo(req["id"].AsUUID(), cb); break;
                    case "make_new_outfit": mgr.makeNewOutfitLinks(req["name"].AsString(), req["show_panel"].AsBool()); break;
                    case "outfit_folder_created": mgr.onOutfitFolderCreated(req["id"].AsUUID(), req["show_panel"].AsBool()); break;
                    case "outfit_folder_created_and_ordered":
                        mgr.onOutfitFolderCreatedAndClothingOrdered(req["id"].AsUUID(), req["show_panel"].AsBool());
                        break;
                    case "move_wearable":
                        mgr.moveWearable(LLInventoryModel.gInventory.getItem(req["id"].AsUUID()), req["closer_to_body"].AsBool());
                        break;
                    case "reorder_wearable": mgr.reorderWearable(req["id"].AsUUID(), req["index"].AsInt()); break;
                    case "reorder_wearable_group": mgr.reorderWearableGroup((LLWearableType.EType)req["type"].AsInt(), uuids(req["ids"])); break;
                    case "persist_wearable_order": mgr.persistWearableOrder((LLWearableType.EType)req["type"].AsInt()); break;
                    case "register_attachment": mgr.registerAttachment(req["item_id"].AsUUID()); break;
                    case "unregister_attachment": mgr.unregisterAttachment(req["item_id"].AsUUID()); break;
                    case "set_attachment_inv_link_enable": mgr.setAttachmentInvLinkEnable(req["value"].AsBool()); break;
                    case "create_wearable":
                    {
                        LLInventoryCallback created = cb;
                        created?.hold();
                        LLUUID parent = req["parent"].AsUUID();
                        bool started = LLAgentWearables.createWearable((LLWearableType.EType)req["type"].AsInt(), req["wear"].AsBool(), parent,
                            created == null ? (Action<LLUUID>)null : id => { created.fire(id); created.release(); });
                        if (!started) created?.release();
                        break;
                    }
                    case "create_standard_wearables":
                        LogWarning("create_standard_wearables: the library's (not ported to C#)");
                        break;
                    case "edit_wearable": LLAgentWearables.editWearable(req["item_id"].AsUUID()); break;
                    case "initial_wearables": aw.processAgentInitialWearablesUpdate(req); break;
                    default:
                        LogWarning("unknown request " + req["what"].AsString());
                        break;
                }
            }
            // a post the request did not take is released unrun
            DropPost(post);
        }

        /// <summary>Logout: everything back to its first state.</summary>
        public static void Reset()
        {
            sPendingRequests.Clear();
            sPosts.Clear();
            sLastAppearanceState = null;
            LLIdleCallbacks.Clear();
            LLWearableHoldingPattern.ResetAll();
            LLWearableList.instance().cleanup();
            LLAgentWearables.gAgentWearables.resetForNextLogin();
            LLAppearanceMgr.instance().reset();
            LLOutfitObserver.instance().reset();
            OutfitAgentState.Reset();
            AttachmentSnapshot.Reset();
            RlvOutfitLocks.Reset();
        }
    }
}
