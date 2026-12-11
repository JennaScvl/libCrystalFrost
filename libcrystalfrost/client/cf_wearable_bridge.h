/*
 * libcrystalfrost - the wearable bridge (API 71, extended by API 72 below): the appearance editor's wearable data model runs in C#
 * (unity/Runtime/Appearance: LLWearableType, LLWearable / LLViewerWearable, LLWearableData, LLWearableList and the
 * self preview); this is the native half it talks to. The library keeps Firestorm's own LLAgentWearables /
 * LLViewerWearable / LLVOAvatarSelf (they bake, save and send the appearance); the C# editor mirrors its edits onto
 * them by op, so the library's composites (cf_bake_raster) and saves follow the editor.
 *
 * Native -> C# (cf_wearable_poll, in order; library thread pushes):
 *   {"ev":"param_table","ok":true,"table":{"b64":...},"definition_version",
 *    "params":[{"id","wearable","edit_group","label","label_min","label_max","tweakable"}...],
 *    "textures":[{"index","name","wearable","local","baked","baked_index","default_id"}...],
 *    "bakes":[{"index","texture","local_textures":[...],"wearables":[...]}...]}
 *       the answer to param_table: "table" is the CF_EVENT_VISUAL_PARAMS layout (libcrystalfrost.h "Renderer visual
 *       parameters") with EVERY avatar_lad.xml parameter (Appearance::fullVisualParamTable()); "params" adds what an
 *       LLViewerVisualParamInfo has that the table lacks (wearable = LLViewerVisualParam::getWearableType(), -1 none);
 *       "textures" is LLAvatarAppearanceDictionary's texture entries (default_id = LLViewerWearable::
 *       getDefaultTextureImageID); definition_version = LLWearable::sCurrentDefinitionVersion. ok false (and
 *       "error") before the agent's avatar and the definitions exist.
 *   {"ev":"self_params","ok":true,"sex","weights":[...],"joints":[[number, skeleton_index, px,py,pz, sx,sy,sz,
 *    flags]...]}
 *       the answer to self_params: the agent avatar's weight of each full-table parameter (table order, LLVisualParam::
 *       getWeight()), its sex, and each full-table owned joint's current position / scale (SL axes, LLJoint::
 *       getPosition() / getScale(); flags = cf_character_joint_flags): the resting values the C# self preview
 *       starts from (LLAvatarVisualParams.applyWeights).
 *   {"ev":"worn","wearables":[{"type","index","item_id","asset_id","name"}...]}
 *       LLAgentWearables' worn wearables in LLWearableData order (per type, bottom to top); sent when it changes and
 *       on op worn.
 *   {"ev":"asset","request_id","asset_id","asset_type","ok","status","data":{"b64":...}}
 *       the answer to fetch (LLWearableList::getAsset's gAssetStorage->getAssetData; data = the asset's bytes, the
 *       wearable text LLWearable::importStream reads).
 *   {"ev":"stored","request_id","ok","status","asset_id","transaction_id"}
 *       the answer to store (LLViewerWearable::saveNewAsset's gAssetStorage->storeAssetData).
 *   {"ev":"saved","type","index","ok","asset_id"}   save_wearable ran (gAgentWearables.saveWearable) and its new
 *       wearable (asset_id = the new asset) is worn; the inventory update is Firestorm's own.
 *
 * C# -> native (cf_wearable_op, run on the library thread in order):
 *   param_table   self_params   worn                                 the answers above
 *   fetch{request_id, asset_id, asset_type}                            gAssetStorage->getAssetData
 *   store{request_id, asset_type, data:{b64} | text}                   LLTransactionID::generate, makeAssetID,
 *                                                                      LLFileSystem write, storeAssetData
 *   edit_begin{disable_camera_switch?}                                 LLVOAvatarSelf::onCustomizeStart; the
 *                                                                      preview hold starts (below)
 *   edit_end{disable_camera_switch?}                                   LLVOAvatarSelf::onCustomizeEnd; the hold ends
 *   morph_camera{joint, target_offset:[x,y,z], camera_offset:[x,y,z]}  API 73: LLPanelEditWearable::changeCamera's
 *                                                                      camera half (gMorphView's target joint and
 *                                                                      offsets, setFocusOnAvatar(false, animating),
 *                                                                      LLMorphView::updateCamera); only with
 *                                                                      AppearanceCameraMovement. Fire and forget.
 *   set_params{type, index, params:[[id, weight]...]}                  LLScrollingPanelParamBase::onSliderMoved:
 *                                                                      wearable->setVisualParamWeight(id, w, false)
 *                                                                      each, wearable->writeToAvatar(gAgentAvatarp),
 *                                                                      gAgentAvatarp->updateVisualParams(). Texture
 *                                                                      layer parameters invalidate their composites
 *                                                                      (LLVOAvatarSelf::invalidateComposite), which
 *                                                                      recomposite as Firestorm throttles them
 *                                                                      (LLViewerTexLayerSetBuffer::requestUpdate /
 *                                                                      isReadyToUpdate, one composite in flight).
 *   set_texture{type, index, te, id}                                   LLPanelEditWearable::onTexturePickerCommit:
 *                                                                      getFetchedTexture(id) (IMG_DEFAULT ->
 *                                                                      IMG_DEFAULT_AVATAR), setLocalTexture(te,
 *                                                                      image, false, index), wearableUpdated(type,
 *                                                                      false)
 *   revert{type, index}                                                LLAgentWearables::revertWearable
 *   save_values{type, index}                                           LLViewerWearable::saveValues
 *   save_wearable{type, index, name?}                                  LLAgentWearables::saveWearable(type, index,
 *                                                                      true, name)
 *
 * Preview hold. Between edit_begin and edit_end, the C# self preview (LLAvatarVisualParams over the full table)
 * draws every visual parameter's blend shapes and joints of the agent's avatar: CF_EVENT_AVATAR_MOTIONS carries none
 * of them for it (cf_render_emit.cpp), as for a joined avatar's renderer visual parameters; CF_EVENT_AVATAR_APPEARANCE
 * still lists them, at the library's values, and the renderer overrides them with its preview's. When the hold ends,
 * the next CF_EVENT_AVATAR_MOTIONS carries them all again and the appearance is sent again.
 *
 * Local composites. While the agent's avatar uses its local appearance (LLVOAvatar::isUsingLocalAppearance(),
 * from edit_begin), each finished local composite (a texture layer set's update, cf_bake_raster) goes to the
 * renderer as a CF_EVENT_TEXTURE (RGBA8, its own new UUID as the key, GL row order like every texture), and the
 * avatar's CF_EVENT_AVATAR_APPEARANCE names it as that bake (instead of the server bake) from then on; the previous
 * one gets CF_EVENT_TEXTURE_RELEASED once the appearance no longer names it.
 *
 * API 72 - the outfit bridge (client/cf_outfit_bridge.{h,cpp}). Firestorm's outfit / wearing logic (LLAppearanceMgr,
 * LLAgentWearables' decisions, LLInitialWearablesFetch, LLOutfitObserver's dirty state, the attachments' COF links)
 * runs in C# on Unity's main thread. The library keeps a PASSIVE wearable store (its LLAgentWearables /
 * LLViewerWearable objects, which its avatar, texture layers, cf_bake_raster, AgentSetAppearance and RLVa read) and
 * the network work. On the same queues:
 *
 * Native -> C# (cf_wearable_poll):
 *   {"ev":"request","what":W, ...}   a seam: a native caller asked for an outfit action; the C# runs Firestorm's
 *       function. "cb" (a held native LLInventoryCallback, 0 none) and "post" (a held nullary_func_t, 0 none = no_op)
 *       must be answered with the ops callback_fire / callback_release / post_update exactly where Firestorm would
 *       fire / destroy / call them. The C# runs requests in order, after its inventory mirror's dump_done (requests that
 *       arrive earlier, e.g. the login's update_from_cof, wait for it). W and its fields:
 *         wear_items{ids:[...], do_update, replace, cb}           LLAppearanceMgr::wearItemsOnAvatar / wearItemOnAvatar
 *                                                                   (wear_multiple, the inventory menus, drops, RLVa)
 *         remove_items{ids:[...], immediate_delete, post, cb}     removeItemsFromAvatar / removeItemFromAvatar
 *         wear_category{id, name, preferred_type, copy, append}   wearInventoryCategory (the id may be a folder the
 *                                                                   C# mirror has; wear_category()'s "Quick Appearance"
 *                                                                   stand-in carries the real folder id)
 *         wear_category_final{id, copy, append}                    wearCategoryFinal
 *         wear_category_on_avatar{id, append}                      wearInventoryCategoryOnAvatar
 *         wear_outfit_by_name{name}                                wearOutfitByName
 *         change_outfit{proceed, id, append}                       changeOutfit
 *         replace_outfit{id}                                       replaceCurrentOutfit
 *         add_category{id}                                         addCategoryToCurrentOutfit
 *         take_off_outfit{id}                                      takeOffOutfit
 *         rename_outfit{id} / remove_outfit_photo{id}              renameOutfit / removeOutfitPhoto
 *         set_outfit_locked{locked}                                setOutfitLocked
 *         update_from_cof{enforce_item_restrictions, enforce_ordering, post}   updateAppearanceFromCOF (also the
 *                                                                   login's set_flags_and_update_appearance and every
 *                                                                   native LLUpdateAppearanceOnDestroy's destructor)
 *         update_from_cof_and_edit{item_id}                        ~LLUpdateAppearanceAndEditWearableOnDestroy
 *         update_cof_category{id, append}                          updateCOF(category, append)
 *         update_cof_items{body_items, wear_items, obj_items, gest_items:[item ids], append, outfit_id, cb}
 *                                                                   updateCOF(arrays) (RlvForceWear::done)
 *         enforce_cof_item_restrictions{cb}                        enforceCOFItemRestrictions
 *         shallow_copy_category{src_id, dst_id, cb} / shallow_copy_category_contents{src_id, dst_id, cb} /
 *         slam_category_links{src_id, dst_id, include_folder_links, cb}
 *         purge_base_outfit_link{id, cb} / create_base_outfit_link{id, cb}
 *         add_cof_item_link{id, description, cb}                   addCOFItemLink (LLAttachmentsMgr's
 *                                                                   linkRecentlyArrivedAttachments, LLAgentWearables'
 *                                                                   AddWearableToAgentInventoryCallback)
 *         remove_cof_item_links{id, immediate_delete, cb}          removeCOFItemLinks
 *         remove_cof_links_of_type{type, cb}                       removeCOFLinksOfType
 *         remove_all_clothes{} / remove_all_attachments{}
 *         update_is_dirty{} / update_base_outfit{} / wear_base_outfit{} / copy_library_gestures{} /
 *         first_fully_visible{}
 *         update_clothing_ordering_info{id, cb}                    (id null: the COF)
 *         make_new_outfit{name, show_panel}                        makeNewOutfitLinks
 *         outfit_folder_created{id, show_panel} / outfit_folder_created_and_ordered{id, show_panel}
 *         move_wearable{id, closer_to_body} / reorder_wearable{id, index} / reorder_wearable_group{type, ids} /
 *         persist_wearable_order{type}
 *         register_attachment{item_id}                             LLVOAvatarSelf::attachObject (the library already
 *                                                                   ran LLAttachmentsMgr::onAttachmentArrived)
 *         unregister_attachment{item_id}                           LLVOAvatarSelf::detachObject (the library already
 *                                                                   ran onDetachCompleted; the C# runs "if
 *                                                                   (mAttachmentInvLinkEnabled && isLinkedInCOF)
 *                                                                   removeCOFItemLinks")
 *         set_attachment_inv_link_enable{value}                    setAttachmentInvLinkEnable (login, initial outfit)
 *         create_wearable{type, wear, parent, cb}                  LLAgentWearables::createWearable (cb: created_cb,
 *                                                                   fire it with the new item id)
 *         create_standard_wearables{}                              LLAgentWearables::createStandardWearables
 *         edit_wearable{item_id}                                   LLAgentWearables::editWearable
 *         initial_wearables{current_outfit_id, wearables:[{type, item_id, asset_id}...]}
 *                                                                   processAgentInitialWearablesUpdate (OpenSim's
 *                                                                   AgentWearablesUpdate): the C# runs
 *                                                                   LLInitialWearablesFetch (add, startFetch, done)
 *   {"ev":"applied","serial","wearables_loaded","wearables":[{"type","index","item_id","asset_id","name"}...]}
 *       a set_worn finished: the passive store's wearables after setWearableOutfit (serial = the op's)
 *   {"ev":"attachments","objects":[{"object_id","item_id","local_id","point","point_name","hud","temp","animated"}...],
 *    "avatar_valid","complete"(LLAttachmentsMgr::isAttachmentStateComplete),"fully_loaded","editing_appearance",
 *    "max_attachments","max_animated_attachments","sex","central_bake_version"(-1 no region),"bakes_on_mesh",
 *    "initial_attachments_requested","wearables_loaded","appearance_service_url","pending_attachment_links":[item ids],
 *    "active_gestures":[item ids],
 *    "in_second_life","has_region","first_login","outfit_chosen","camera_customize_avatar","possibly_broken_links"
 *    (gInventory.hasPosiblyBrockenLinks),"settings":{DebugAvatarAppearanceMessage, DebugAvatarExperimentalServer-
 *    AppearanceUpdate, DebugForceAppearanceRequestFailure, MaxWearableWaitTime, ForceInitialCOFDelay,
 *    InventoryDebugSimulateLateOpRate, InventoryDebugSimulateOpFailureRate, ForceAssetFail, ForceMissingType,
 *    OutfitOperationsTimeout, DebugAvatarAppearanceServiceURLOverride}}
 *       the self avatar + agent state snapshot (also sent with no avatar once the agent state changes, e.g. region arrival); sent when anything in it changes (checked 4x a second) and on op attachments
 *   {"ev":"rlv","enabled", and when enabled: "wearable_add_locked":[type],"wearable_rem_locked":[type],
 *    "attach_add_locked_points":[point],"attach_rem_locked_points":[point],"attach_rem_locked_objects":[object id],
 *    "has_locked_hud","folder_locks":[{"folder_id","lock":"add"|"rem","permission":"allow"|"deny",
 *    "scope":"node"|"subtree","source_type"(RlvFolderLocks::ELockSourceType),"rlv_object"}...] (the resolved
 *    m_LockedFolderMap), "root_lock_type"(ERlvLockMask bits), "folder_lock_add_count","folder_lock_rem_count",
 *    "locked_attachments_rem":[item id],"locked_wearables_rem":[item id] (RlvFolderLocks' COF look-ups),
 *    "shared_root","behaviours":[active behaviour names]}
 *       the RLVa wear / detach lock snapshot; sent when it changes and on op rlv
 *   {"ev":"outfit_test","ok","error"}   the answer to outfit_test
 *
 * C# -> native (cf_wearable_op), API 72:
 *   set_worn{serial, wearables:[{type, item_id, asset_id, name, asset_type?}...]}
 *       where Firestorm calls LLAppearanceMgr::updateAgentWearables(holder): the found list in holding-pattern order.
 *       The library loads each asset through its LLWearableList (MaxWearableWaitTime), then runs updateAgentWearables'
 *       RLVa wear / take-off notifications and LLAgentWearables::setWearableOutfit (avatar, composites, legacy
 *       AgentSetAppearance); answers "applied". A newer set_worn supersedes one still loading.
 *   update_attachments{item_ids}       updateAppearanceFromCOF's "Update attachments to match those requested" block
 *                                      (pending links, findAttachmentsAddRemoveInfo, clearAttachmentOverrides,
 *                                      userRemoveMultipleAttachments, overrides, userAttachMultipleAttachments)
 *   attach{items:[{item_id, point?, add?, rlv_force?}]}   LLAttachmentsMgr::addAttachmentRequest each
 *   attach_items{item_ids}             LLAgentWearables::userAttachMultipleAttachments
 *   detach{item_ids}                   LLAgentWearables::userRemoveMultipleAttachments (the objects worn for them)
 *   detach_into_inventory{item_ids}    LLVOAvatarSelf::detachAttachmentIntoInventory each
 *   attachment_links_done{item_ids}    LLAttachmentsMgr::clearPendingAttachmentLink each
 *   activate_gestures{item_ids} / deactivate_gestures{item_ids}   LLGestureMgr
 *   server_appearance_update{}         LLAppearanceMgr::requestServerAppearanceUpdate (the UpdateAvatarAppearance
 *                                      coroutine, its COF version checks and retries stay native: network)
 *   sync_cof_version{}                 syncCofVersionAndRefresh (IncrementCOFVersion, then a server appearance update)
 *   legacy_appearance{}                gAgent.sendAgentSetAppearance (OpenSim, cf_bake_raster)
 *   agent_wearables_update{} / dummy_agent_wearables_update{}   sendAgentWearablesUpdate / sendDummyAgentWearablesUpdate
 *   save_wearable_as{type, index, name, description, save_in_lost_and_found}   LLAgentWearables::saveWearableAs
 *   notify_loading{started}            gAgentWearables.notifyLoadingStarted / notifyLoadingFinished
 *   set_crossing_region{value}         gAgentAvatarp->setIsCrossingRegion (wearInventoryCategory)
 *   set_outfit_chosen{value}           gAgent.setOutfitChosen (LLWearFolderHandler)
 *   appearance_state{attachment_links_enabled?, outfit_dirty?, outfit_locked?, in_update?, doomed_temp_attachments?,
 *                    holding_patterns?, copy_operations?}
 *                                      the C# LLAppearanceMgr's state the native readers use (LLAttachmentsMgr's link
 *                                      gate, LLOutfitObserver's COF-saved signal, isInUpdateAppearanceFromCOF,
 *                                      shouldRemoveTempAttachment, LLVOAvatarSelf::checkStuckAppearance); fields
 *                                      left out keep their values
 *   callback_fire{cb, id} / callback_release{cb} / post_update{post, run?}   the held seam callbacks
 *   rlv_force_wear_done{}              RlvForceWear::updatePendingAttachments (normally the held post of the
 *                                      update_from_cof RlvForceWear's LLUpdateAppearanceOnDestroy asks for)
 *   attachments{} / rlv{}              re-send the snapshots
 *   outfit_test{}                      (test harnesses) the bridge's self test, answered by outfit_test
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "lluuid.h"
#include "stdtypes.h"

namespace cf
{
namespace wearable_bridge
{
    // ---- library thread ----
    void init();
    void tick();

    // The preview hold (between edit_begin and edit_end).
    bool holdingSelf();
    // Whether the agent's appearance must be sent again (a local composite or the hold changed); clears it.
    bool takeSelfAppearanceDirty();
    // The local composite the renderer has for a bake (EBakedTextureIndex = cf_bake), null if none.
    LLUUID localComposite(S32 baked_index);
    // The appearance no longer names this local composite: CF_EVENT_TEXTURE_RELEASED.
    void releaseLocalComposite(const LLUUID& id);
    // A layer set's local composite finished (port/llviewertexlayer.cpp): sent on a worker.
    void onLocalComposite(S32 baked_index, const std::vector<U8>& rgba, S32 width, S32 height);
    // API 72: queues an event for cf_wearable_poll (the outfit bridge's events, client/cf_outfit_bridge.cpp).
    void pushEvent(std::string json);

    // ---- any thread (the C API) ----
    int32_t poll(char* buffer, int32_t capacity);
    void    op(const char* json);
}
}
