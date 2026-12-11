// libcrystalfrost - Firestorm's texture / material picker logic (LLFloaterTexturePicker, indra/newview/
// lltexturectrl.cpp) for the renderer's own window: the image id and its original, Default / Blank / None /
// Transparent, the UUID field (FS:Chaser), the modes (inventory, local, bake), the inventory panel's selection and
// filter (LLPickerInventoryPanel over the C# inventory mirror), apply immediately (TextureLivePreview), the
// permission rules (no-copy items never apply at once, the UUID shown only for full-permission items), Select /
// Cancel and the drag and drop target. Firestorm's order and names are kept; the drawing (preview, rows) is the
// renderer's, from what this exposes. Runs on Unity's main thread; nothing waits on the library.
//
// Not here (the renderer shows them unported): the "Local" mode (LLLocalBitmapMgr / LLLocalGLTFMaterialMgr), the
// pipette (LLToolPipette picks a face in the library), the material sphere preview (GL), the context cone.
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;
using CrystalFrost.Runtime.Inventory;

namespace CrystalFrost.Runtime.UI.Pickers
{
    public sealed class LLFloaterTexturePicker
    {
        /// <summary>EPickInventoryType (lltexturectrl.h).</summary>
        public enum EPickInventoryType
        {
            PICK_TEXTURE_MATERIAL = 0,
            PICK_TEXTURE = 1,
            PICK_MATERIAL = 2,
        }

        /// <summary>LLPickerSource.</summary>
        public enum LLPickerSource
        {
            PICKER_INVENTORY,
            PICKER_LOCAL,
            PICKER_BAKE,
            PICKER_UNKNOWN, // on cancel, default ids
        }

        /// <summary>LLTextureCtrl::ETexturePickOp.</summary>
        public enum ETexturePickOp
        {
            TEXTURE_CHANGE,
            TEXTURE_SELECT,
            TEXTURE_CANCEL,
        }

        // EAcceptance (llui.h)
        public const int ACCEPT_NO = 1;
        public const int ACCEPT_YES_SINGLE = 5;

        // EDragAndDropType (llui.h) for the cargo the picker takes
        public const int DAD_TEXTURE = 1;
        public const int DAD_MESH = 15;
        public const int DAD_MATERIAL = 19;

        // ids (llavatarappearancedefines / lluuid constants)
        public static readonly LLUUID BLANK_MATERIAL_ASSET_ID = new LLUUID("968cbad0-4dad-d64e-71b5-72bf13ad051a");
        public static readonly LLUUID DEFAULT_OBJECT_TEXTURE = new LLUUID("89556747-24cb-43ed-920b-47caed15465f");
        public static readonly LLUUID IMG_USE_BAKED_HEAD = new LLUUID("5a9f4a74-30f2-821c-b88d-70499d3e7183");
        public static readonly LLUUID IMG_USE_BAKED_UPPER = new LLUUID("ae2de45c-d252-50b8-5c6e-19f39ce79317");
        public static readonly LLUUID IMG_USE_BAKED_LOWER = new LLUUID("24daea5f-0539-cfcf-047f-fbc40b2786ba");
        public static readonly LLUUID IMG_USE_BAKED_EYES = new LLUUID("52cc6bb6-2ee5-e632-d3ad-50197b1dcb8a");
        public static readonly LLUUID IMG_USE_BAKED_SKIRT = new LLUUID("43529ce8-7faa-ad92-165a-bc4078371687");
        public static readonly LLUUID IMG_USE_BAKED_HAIR = new LLUUID("09aac1fb-6bce-0bee-7d44-caac6dbb6c63");
        public static readonly LLUUID IMG_USE_BAKED_LEFTARM = new LLUUID("ff62763f-d60a-9855-890b-0c96f8f8cd98");
        public static readonly LLUUID IMG_USE_BAKED_LEFTLEG = new LLUUID("8e915e25-31d1-cc95-ae08-d58a47488251");
        public static readonly LLUUID IMG_USE_BAKED_AUX1 = new LLUUID("9742065b-19b5-297c-858a-29711d539043");
        public static readonly LLUUID IMG_USE_BAKED_AUX2 = new LLUUID("03642e83-2bd1-4eb9-34b4-4c47ed586d2d");
        public static readonly LLUUID IMG_USE_BAKED_AUX3 = new LLUUID("edd51b77-fc10-ce7a-4b3d-011dfc349e4f");

        // onBakeTextureSelect / changeMode: the combo's values 0..10
        private static readonly LLUUID[] sBakedIds =
        {
            IMG_USE_BAKED_HEAD, IMG_USE_BAKED_UPPER, IMG_USE_BAKED_LOWER, IMG_USE_BAKED_EYES, IMG_USE_BAKED_SKIRT,
            IMG_USE_BAKED_HAIR, IMG_USE_BAKED_LEFTARM, IMG_USE_BAKED_LEFTLEG, IMG_USE_BAKED_AUX1, IMG_USE_BAKED_AUX2,
            IMG_USE_BAKED_AUX3,
        };

        /// <summary>LLAvatarAppearanceDictionary::isBakedImageId.</summary>
        public static bool isBakedImageId(LLUUID id) => Array.IndexOf(sBakedIds, id) >= 0;

        /// <summary>sLastPickerMode: the mode the last picker closed in.</summary>
        public static int sLastPickerMode;

        // ---- state (constructor) ----
        private readonly LLUUID mOriginalImageAssetID;
        private LLUUID mImageAssetID;
        private readonly LLUUID mTransparentImageAssetID;
        private readonly LLUUID mDefaultImageAssetID;
        private readonly LLUUID mBlankImageAssetID;
        private readonly bool mAllowNoTexture;
        private readonly string mLabel;
        private bool mTentative;
        private bool mActive = true;
        private uint mImmediateFilterPermMask;
        private readonly uint mDnDFilterPermMask;
        private bool mCanApply = true;
        private bool mCanPreview = true;
        private bool mLimitsSet;
        private int mMaxDim = int.MaxValue;
        private int mMinDim;
        private bool mPreviewSettingChanged;
        private bool mBakeTextureEnabled;
        private bool mLocalTextureEnabled;
        private bool mNoCopyTextureSelected;
        private EPickInventoryType mInventoryPickType;
        private bool mCanApplyImmediately;
        private bool mViewModelDirty;
        private readonly Func<bool> mTextureLivePreview;

        // ---- widgets the logic sets (the renderer shows them) ----
        /// <summary>mModeSelector's selected index.</summary>
        public int mModeIndex { get; private set; }
        /// <summary>The "TextureKey" line editor's text (FS:Chaser) and its revision.</summary>
        public string mTextureKey { get; private set; } = "";
        public int mTextureKeyRev { get; private set; }
        /// <summary>The "apply_immediate_check" value.</summary>
        public bool mApplyImmediateCheck { get; private set; }
        /// <summary>The "preview_disabled" text's visibility (setCanApply).</summary>
        public bool mPreviewDisabledVisible { get; private set; }
        /// <summary>The "apply_immediate_check" visibility (setCanApply).</summary>
        public bool mApplyImmediateVisible { get; private set; } = true;
        /// <summary>The "l_bake_use_texture_combo_box" selected value (-1: None).</summary>
        public int mBakeComboValue { get; private set; } = -1;
        /// <summary>The title (postBuild / setInventoryPickType).</summary>
        public string mTitle { get; private set; }

        /// <summary>The inventory panel.</summary>
        public readonly LLPickerInventoryPanel mInventoryPanel = new LLPickerInventoryPanel();

        /// <summary>mOnFloaterCommitCallback(op, source, asset id, inventory id, tracking id).</summary>
        public Action<ETexturePickOp, LLPickerSource, LLUUID, LLUUID, LLUUID> mOnFloaterCommitCallback;
        /// <summary>mOnFloaterCloseCallback.</summary>
        public Action mOnFloaterCloseCallback;
        /// <summary>closeFloater (Select / Cancel).</summary>
        public Action onCloseRequested;
        /// <summary>gSavedSettings.setBOOL("TextureLivePreview", ...).</summary>
        public Action<bool> saveTextureLivePreview;

        /// <summary>Bumped when anything the window shows changed.</summary>
        public int Version { get; private set; }

        /// <summary>
        /// LLFloaterTexturePicker(owner, image_asset_id, default_image_asset_id, blank_image_asset_id, tentative,
        /// allow_no_texture, label, immediate_filter_perm_mask, dnd_filter_perm_mask, can_apply_immediately,
        /// fallback_image, pick_type) and postBuild. pickStrings: the floater's strings "pick title", "pick_texture",
        /// "pick_material". transparentImageAssetID: gSavedSettings "UIImgTransparentUUID"; textureLivePreview:
        /// gSavedSettings "TextureLivePreview"; showLibrary: "FSShowLibraryFolder".
        /// </summary>
        public LLFloaterTexturePicker(LLUUID image_asset_id, LLUUID default_image_asset_id, LLUUID blank_image_asset_id,
                                      bool tentative, bool allow_no_texture, string label,
                                      uint immediate_filter_perm_mask, uint dnd_filter_perm_mask,
                                      bool can_apply_immediately, EPickInventoryType pick_type,
                                      LLUUID transparentImageAssetID, Func<bool> textureLivePreview, bool showLibrary,
                                      string pickTitle, string pickTexture, string pickMaterial)
        {
            mImageAssetID = image_asset_id;
            mOriginalImageAssetID = image_asset_id;
            mTransparentImageAssetID = transparentImageAssetID;
            mDefaultImageAssetID = default_image_asset_id;
            mBlankImageAssetID = blank_image_asset_id;
            mAllowNoTexture = allow_no_texture;
            mLabel = label ?? "";
            mImmediateFilterPermMask = immediate_filter_perm_mask;
            mDnDFilterPermMask = dnd_filter_perm_mask;
            mInventoryPickType = pick_type;
            mTentative = tentative;
            mCanApplyImmediately = can_apply_immediately;
            mTextureLivePreview = textureLivePreview ?? (() => true);
            sPickTitle = pickTitle ?? "Pick:";
            sPickTexture = pickTexture ?? "Pick: Texture";
            sPickMaterial = pickMaterial ?? "Pick: Material";
            mInventoryPanel.setShowLibrary(showLibrary);
            postBuild();
        }

        private string sPickTitle, sPickTexture, sPickMaterial;

        private void postBuild()
        {
            if (mLabel.Length > 0)
            {
                // <FS:Ansariel> Missing whitespace
                mTitle = sPickTitle + " " + mLabel;
            }

            // <FS:Ansariel> FIRE-30431: Keep radio button mode selection in texture selection
            mModeIndex = 0;

            // to avoid having to make an assumption about which option is selected at startup, we call the same
            // function that is triggered when a texture/materials/both choice is made
            refreshInventoryFilter();

            mInventoryPanel.setFilterPermMask(mImmediateFilterPermMask);

            if (mImageAssetID.notNull() || mInventoryPickType == EPickInventoryType.PICK_MATERIAL)
            {
                LLViewerInventoryItem itemp = findInvItem(mImageAssetID, false);
                LLUUID item_id = itemp != null ? itemp.getUUID() : LLUUID.Null;

                mInventoryPanel.setSelection(item_id);

                if (item_id.notNull() && itemp != null)
                {
                    if (!itemp.allowCopyBy(agentID()))
                    {
                        mNoCopyTextureSelected = true;
                    }
                }
            }
            // Don't call before setSelection, setSelection will mark view as dirty
            mInventoryPanel.onSelectionChange = onSelectionChange;

            mNoCopyTextureSelected = false;

            mApplyImmediateCheck = mCanApplyImmediately && mTextureLivePreview();

            setBakeTextureEnabled(mInventoryPickType != EPickInventoryType.PICK_MATERIAL);
            if (mTitle == null)
            {
                mTitle = mInventoryPickType == EPickInventoryType.PICK_MATERIAL ? sPickMaterial : sPickTexture;
            }
            Version++;
        }

        private static LLUUID agentID() => LLInventoryModel.gInventory.getAgentID();

        // ---- accessors -----------------------------------------------------------------------------------------------
        public LLUUID getAssetID() => mImageAssetID;
        public LLUUID getOriginalAssetID() => mOriginalImageAssetID;
        public LLUUID getDefaultImageAssetID() => mDefaultImageAssetID;
        public LLUUID getBlankImageAssetID() => mBlankImageAssetID;
        public bool getTentative() => mTentative;
        public void setTentative(bool tentative) { mTentative = tentative; Version++; }
        public bool getActive() => mActive;
        public EPickInventoryType getInventoryPickType() => mInventoryPickType;
        public bool isViewModelDirty() => mViewModelDirty;
        public bool getLocalTextureEnabled() => mLocalTextureEnabled;
        public bool getBakeTextureEnabled() => mBakeTextureEnabled;

        public void setActive(bool active)
        {
            mActive = active;
            Version++;
        }

        public void setCanApplyImmediately(bool b)
        {
            mCanApplyImmediately = b;
            mApplyImmediateCheck = mCanApplyImmediately && mTextureLivePreview();
            Version++;
        }

        /// <summary>apply_immediate_check's enabled state (setCanApplyImmediately).</summary>
        public bool isApplyImmediateEnabled() => mCanApplyImmediately;

        // ---- draw()'s widget state -------------------------------------------------------------------------------------

        /// <summary>draw(): mSelectBtn->setEnabled(mActive && mCanApply && valid_dims && !getTentative()).</summary>
        public bool isSelectEnabled(bool valid_dims) => mActive && mCanApply && valid_dims && !getTentative();
        public bool isDefaultEnabled() => mImageAssetID != mDefaultImageAssetID || getTentative();
        public bool isBlankEnabled() => (mImageAssetID != mBlankImageAssetID && mBlankImageAssetID.notNull()) || getTentative();
        public bool isNoneEnabled() => mAllowNoTexture && (mImageAssetID.notNull() || getTentative());
        // <FS:PP> FIRE-5082: "Transparent" button in Texture Panel
        public bool isTransparentEnabled() => (mImageAssetID != mTransparentImageAssetID && mTransparentImageAssetID.notNull()) || getTentative();
        /// <summary>The "Multiple" label over the preview (draw: tentative and not dirty).</summary>
        public bool isTentativeLabelVisible() => getTentative() && !mViewModelDirty;

        /// <summary>
        /// updateImageStats for a texture whose full size is width x height (0: not known yet; known false: no
        /// texture). Returns whether the dimensions are valid; dimensions gets the "[DIMENSIONS]" text, warning the
        /// "[TEXDIM]" text when they aren't.
        /// </summary>
        public bool updateImageStats(bool has_texture, int width, int height, bool is_material, out string dimensions, out string warning)
        {
            bool result = true;
            dimensions = "";
            warning = "";
            if (is_material)
            {
                if (width > 0 && height > 0)
                {
                    dimensions = width + " x " + height;
                }
                else if (has_texture)
                {
                    dimensions = "[? x ?]";
                }
            }
            else if (has_texture)
            {
                if (width > 0 && height > 0)
                {
                    if ((mLimitsSet && (width != height)) || width < mMinDim || width > mMaxDim || height < mMinDim || height > mMaxDim)
                    {
                        warning = width + "x" + height;
                        result = false;
                    }
                    else
                    {
                        dimensions = width + " x " + height;
                    }
                }
                else
                {
                    dimensions = "[? x ?]";
                }
            }
            return result;
        }

        /// <summary>"[MINTEXDIM]" of the warning (setMinDimentionsLimits).</summary>
        public string getMinDimText() => mMinDim + "x" + mMinDim;

        public void setMinDimentionsLimits(int min_dim)
        {
            mMinDim = min_dim;
            mLimitsSet = true;
            Version++;
        }

        // ---- widget visibility by mode (changeMode, updateImageStats) ---------------------------------------------------

        public bool isInventoryModeVisible() => mModeIndex == (int)LLPickerSource.PICKER_INVENTORY;
        public bool isLocalModeVisible() => mModeIndex == (int)LLPickerSource.PICKER_LOCAL;
        public bool isBakeModeVisible() => mModeIndex == (int)LLPickerSource.PICKER_BAKE;

        // ---- the image id ----------------------------------------------------------------------------------------------

        public void setImageID(LLUUID image_id, bool set_selection = true)
        {
            if (((mImageAssetID != image_id) || getTentative()) && mActive)
            {
                mNoCopyTextureSelected = false;
                mViewModelDirty = true;
                mImageAssetID = image_id;

                if (isBakedImageId(mImageAssetID))
                {
                    // <FS:Ansariel> FIRE-30431: Keep radio button mode selection in texture selection
                    if (mBakeTextureEnabled && mModeIndex != 2)
                    {
                        mModeIndex = 2;
                        onModeSelect();
                    }
                }
                else
                {
                    if (mModeIndex == 2)
                    {
                        mModeIndex = 0;
                        onModeSelect();
                    }

                    LLUUID item_id = LLUUID.Null;
                    LLViewerInventoryItem selected = mInventoryPanel.getSelectedItem();
                    if (selected != null)
                    {
                        if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL
                            && mImageAssetID == BLANK_MATERIAL_ASSET_ID
                            && selected.getAssetUUID().isNull())
                        {
                            item_id = selected.getUUID();
                        }
                        else if (selected.getAssetUUID() == mImageAssetID)
                        {
                            item_id = selected.getUUID();
                        }
                    }
                    if (item_id.isNull())
                    {
                        item_id = findItemID(mImageAssetID, false);
                    }
                    if (item_id.isNull())
                    {
                        mInventoryPanel.clearSelection();
                        //<FS:Chaser> Clear out the UUID instead of keeping the last value
                        setTextureKey(LLUUID.Null.asString());
                    }
                    else
                    {
                        LLViewerInventoryItem itemp = LLInventoryModel.gInventory.getItem(item_id);
                        //<FS:Chaser> Texture UUID picker
                        if (itemp != null)
                        {
                            bool copy = itemp.allowCopyBy(agentID());
                            bool mod = itemp.allowModifyBy(agentID());
                            bool xfer = itemp.allowOperationBy(LLPermissionsFlags.PERM_TRANSFER, agentID());

                            if (!copy)
                            {
                                // no copy texture
                                mApplyImmediateCheck = false;
                                mNoCopyTextureSelected = true;
                            }

                            //Verify permissions before revealing UUID.
                            setTextureKey(copy && mod && xfer ? image_id.asString() : LLUUID.Null.asString());
                        }
                        else
                        {
                            setTextureKey(LLUUID.Null.asString());
                        }
                        // </FS:Chaser>
                    }

                    if (set_selection)
                    {
                        // This is going to cause a callback
                        mInventoryPanel.setSelection(item_id);
                    }
                }
                Version++;
            }
        }

        public void setImageIDFromItem(LLViewerInventoryItem itemp, bool set_selection = true)
        {
            LLUUID asset_id = itemp.getAssetUUID();
            if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL && asset_id.isNull())
            {
                // If an inventory item has a null asset, consider it a valid blank material(gltf)
                asset_id = BLANK_MATERIAL_ASSET_ID;
            }
            setImageID(asset_id, set_selection);
            setTentative(false);
        }

        private void setTextureKey(string text)
        {
            if (mTextureKey != text)
            {
                mTextureKey = text;
                mTextureKeyRev++;
            }
        }

        /// <summary>The user typed in the UUID field (it keeps the text until Apply UUID).</summary>
        public void onTextureKeyEdited(string text)
        {
            mTextureKey = text ?? "";
        }

        // ---- inventory lookups -------------------------------------------------------------------------------------------

        public LLViewerInventoryItem findInvItem(LLUUID asset_id, bool copyable_only, bool ignore_library = false)
        {
            if (asset_id.isNull())
            {
                // null asset id means, no material or texture assigned
                return null;
            }

            LLUUID loockup_id = asset_id;
            if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL && loockup_id == BLANK_MATERIAL_ASSET_ID)
            {
                // default asset id means we are looking for an inventory item with a default asset UUID (null)
                loockup_id = LLUUID.Null;
            }

            var cats = new System.Collections.Generic.List<LLViewerInventoryCategory>();
            var items = new System.Collections.Generic.List<LLViewerInventoryItem>();
            LLInventoryModel inv = LLInventoryModel.gInventory;

            if (loockup_id.isNull())
            {
                // looking for a material with a null id: filter by type as well (LLAssetIDAndTypeMatches)
                inv.collectDescendentsIf(LLUUID.Null, cats, items, LLInventoryModel.INCLUDE_TRASH,
                    new LLInventoryCollectLambda((c, i) => i != null && i.getAssetUUID() == loockup_id && i.getType() == LLAssetType.EType.AT_MATERIAL));
            }
            else
            {
                inv.collectDescendentsIf(LLUUID.Null, cats, items, LLInventoryModel.INCLUDE_TRASH, new LLAssetIDMatches(loockup_id));
            }

            if (items.Count > 0)
            {
                // search for copyable version first
                foreach (LLViewerInventoryItem itemp in items)
                {
                    if (itemp.allowCopyBy(agentID()))
                    {
                        if (!ignore_library || !inv.isObjectDescendentOf(itemp.getUUID(), inv.getLibraryRootFolderID()))
                        {
                            return itemp;
                        }
                    }
                }
                // otherwise just return first instance, unless copyable requested
                if (copyable_only)
                {
                    return null;
                }
                if (!ignore_library || !inv.isObjectDescendentOf(items[0].getUUID(), inv.getLibraryRootFolderID()))
                {
                    return items[0];
                }
            }

            return null;
        }

        public LLUUID findItemID(LLUUID asset_id, bool copyable_only, bool ignore_library = false)
        {
            LLViewerInventoryItem itemp = findInvItem(asset_id, copyable_only, ignore_library);
            return itemp != null ? itemp.getUUID() : LLUUID.Null;
        }

        // ---- commits -------------------------------------------------------------------------------------------------

        public void commitIfImmediateSet()
        {
            // <FS:Ansariel> FIRE-8298: Apply now checkbox has no effect
            if (!mNoCopyTextureSelected && mCanApply && mCanPreview)
            {
                commitCallback(ETexturePickOp.TEXTURE_CHANGE);
            }
        }

        public void commitCallback(ETexturePickOp op)
        {
            if (mOnFloaterCommitCallback == null)
            {
                return;
            }
            LLUUID asset_id = mImageAssetID;
            LLUUID inventory_id = LLUUID.Null;
            LLUUID tracking_id = LLUUID.Null;
            var mode = (LLPickerSource)mModeIndex;

            switch (mode)
            {
                case LLPickerSource.PICKER_INVENTORY:
                {
                    LLViewerInventoryItem itemp = mInventoryPanel.getSelectedItem();
                    if (mInventoryPanel.getSelectedID().notNull())
                    {
                        if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL
                            && mImageAssetID == BLANK_MATERIAL_ASSET_ID
                            && itemp != null && itemp.getAssetUUID().isNull())
                        {
                            inventory_id = itemp.getUUID();
                        }
                        else if (itemp != null && itemp.getAssetUUID() == mImageAssetID)
                        {
                            inventory_id = itemp.getUUID();
                        }
                        else
                        {
                            mode = LLPickerSource.PICKER_UNKNOWN; // source of id unknown
                        }
                    }
                    else
                    {
                        mode = LLPickerSource.PICKER_UNKNOWN; // source of id unknown
                    }
                    break;
                }
                case LLPickerSource.PICKER_LOCAL:
                    // CF-PORT-NEXT(LOCALTEXTURES): no local units; the id's source is unknown
                    asset_id = mImageAssetID;
                    mode = LLPickerSource.PICKER_UNKNOWN;
                    break;
                case LLPickerSource.PICKER_BAKE:
                    break;
                default:
                    mode = LLPickerSource.PICKER_UNKNOWN; // source of id unknown
                    break;
            }

            mOnFloaterCommitCallback(op, mode, asset_id, inventory_id, tracking_id);
        }

        public void commitCancel()
        {
            if (!mNoCopyTextureSelected && mOnFloaterCommitCallback != null && mCanApply)
            {
                mOnFloaterCommitCallback(ETexturePickOp.TEXTURE_CANCEL, LLPickerSource.PICKER_UNKNOWN, mOriginalImageAssetID, LLUUID.Null, LLUUID.Null);
            }
        }

        // ---- buttons ---------------------------------------------------------------------------------------------------

        public void onBtnSetToDefault()
        {
            setCanApply(true, true);
            setImageID(getDefaultImageAssetID());
            setTentative(false);
            // Deselect in case inventory has a selected item with the same id
            mInventoryPanel.clearSelection();
            commitIfImmediateSet();
        }

        public void onBtnBlank()
        {
            setCanApply(true, true);
            setImageID(getBlankImageAssetID());
            setTentative(false);
            // Deselect in case inventory has a selected item with the same id
            mInventoryPanel.clearSelection();
            commitIfImmediateSet();
        }

        // <FS:PP> FIRE-5082: "Transparent" button in Texture Panel
        public void onBtnTransparent()
        {
            setCanApply(true, true);
            setImageID(mTransparentImageAssetID);
            commitIfImmediateSet();
        }

        public void onBtnNone()
        {
            setCanApply(true, true);
            setImageID(LLUUID.Null);
            setTentative(false);
            // Deselect in case inventory has a selected item with null id
            mInventoryPanel.clearSelection();
            commitIfImmediateSet();
        }

        //<FS:Chaser> UUID texture picker
        public void onBtnApplyTexture()
        {
            setCanApply(true, true);
            LLUUID.TryParse((mTextureKey ?? "").Trim(), out LLUUID id);
            setImageID(id);
            commitIfImmediateSet();
        }

        public void onBtnCancel()
        {
            setImageID(mOriginalImageAssetID);
            mOnFloaterCommitCallback?.Invoke(ETexturePickOp.TEXTURE_CANCEL, LLPickerSource.PICKER_UNKNOWN, mOriginalImageAssetID, LLUUID.Null, LLUUID.Null);
            mViewModelDirty = false;
            onCloseRequested?.Invoke();
        }

        public void onBtnSelect()
        {
            if (mOnFloaterCommitCallback != null)
            {
                commitCallback(ETexturePickOp.TEXTURE_SELECT);
            }
            onCloseRequested?.Invoke();
        }

        /// <summary>onClose: the window closed (by any means).</summary>
        public void onClose()
        {
            mOnFloaterCloseCallback?.Invoke();
            // <FS:Ansariel> FIRE-30431: Keep radio button mode selection in texture selection
            sLastPickerMode = mModeIndex;
            mInventoryPanel.Dispose();
        }

        /// <summary>onOpen: the mode the last picker closed in, when it is available.</summary>
        public void onOpen()
        {
            if (sLastPickerMode != 0
                && (mLocalTextureEnabled || sLastPickerMode != 1)
                && (mBakeTextureEnabled || sLastPickerMode != 2)
                && sLastPickerMode >= 0 && sLastPickerMode <= 2)
            {
                mModeIndex = sLastPickerMode;
                changeMode();
            }
        }

        // ---- the inventory selection -----------------------------------------------------------------------------------

        private void onSelectionChange(LLUUID id, bool user_action)
        {
            if (id.isNull())
            {
                return;
            }
            LLViewerInventoryItem itemp = LLInventoryModel.gInventory.getItem(id);
            mNoCopyTextureSelected = false;
            if (itemp != null)
            {
                // <FS:Chaser> UUID texture picker uses extra permissions, so we do all the fancy stuff here
                bool copy = itemp.allowCopyBy(agentID());
                bool mod = itemp.allowModifyBy(agentID());
                bool xfer = itemp.allowOperationBy(LLPermissionsFlags.PERM_TRANSFER, agentID());

                if (!copy)
                {
                    mNoCopyTextureSelected = true;
                }
                // </FS:Chaser>
                // <FS:Ansariel> FIRE-8298: Apply now checkbox has no effect
                setCanApply(true, true);
                setImageIDFromItem(itemp, false);

                // <FS:Chaser> UUID texture picker permissions continued
                setTextureKey(copy && mod && xfer ? itemp.getAssetUUID().asString() : LLUUID.Null.asString());

                mViewModelDirty = true;

                if (!mPreviewSettingChanged)
                {
                    mCanPreview = mCanApplyImmediately && mTextureLivePreview();
                }
                else
                {
                    mPreviewSettingChanged = false;
                }

                if (user_action && mCanPreview)
                {
                    // only commit intentional selections, not implicit ones
                    commitIfImmediateSet();
                }
            }
            // <FS:Chaser> Clear texture key when item cant be found
            else
            {
                setTextureKey(LLUUID.Null.asString());
            }
            Version++;
        }

        // ---- modes -----------------------------------------------------------------------------------------------------

        /// <summary>The mode radio group committed (onModeSelect).</summary>
        public void onModeSelected(int index)
        {
            if (index == 1 && !mLocalTextureEnabled || index == 2 && !mBakeTextureEnabled || index < 0 || index > 2)
            {
                Version++;
                return;
            }
            mModeIndex = index;
            onModeSelect();
        }

        private void onModeSelect() => changeMode();

        public void changeMode()
        {
            if (mModeIndex == (int)LLPickerSource.PICKER_BAKE)
            {
                int val = -1;
                LLUUID imageID = mImageAssetID;
                int at = Array.IndexOf(sBakedIds, imageID);
                if (at >= 0)
                {
                    val = at;
                }
                mBakeComboValue = val;
            }
            Version++;
        }

        public void onBakeTextureSelect(int type)
        {
            LLUUID imageID = mDefaultImageAssetID;
            if (type >= 0 && type < sBakedIds.Length)
            {
                imageID = sBakedIds[type];
            }
            mBakeComboValue = type;

            setImageID(imageID);
            setTentative(false);
            mViewModelDirty = true;

            if (!mPreviewSettingChanged)
            {
                mCanPreview = mCanApplyImmediately && mTextureLivePreview();
            }
            else
            {
                mPreviewSettingChanged = false;
            }

            if (mCanPreview)
            {
                // only commit intentional selections, not implicit ones
                commitIfImmediateSet();
            }
            Version++;
        }

        public void onApplyImmediateCheck(bool value)
        {
            mApplyImmediateCheck = value;
            saveTextureLivePreview?.Invoke(value);
            // <FS:Ansariel> FIRE-8298: Apply now checkbox has no effect
            setCanApply(true, true);
            commitIfImmediateSet();
        }

        public void setCanApply(bool can_preview, bool can_apply, bool inworld_image = true)
        {
            mPreviewDisabledVisible = !can_preview && inworld_image;
            mApplyImmediateVisible = can_preview;

            mCanApply = can_apply;
            mCanPreview = can_preview ? (mCanApplyImmediately && mTextureLivePreview()) : false;
            mPreviewSettingChanged = true;
            Version++;
        }

        public void onFilterEdit(string search_string)
        {
            mInventoryPanel.setFilterSubString(search_string);
            Version++;
        }

        public void refreshInventoryFilter()
        {
            uint filter_types = 0x0;

            if (mInventoryPickType == EPickInventoryType.PICK_TEXTURE_MATERIAL)
            {
                filter_types |= 0x1u << (int)LLInventoryType.EType.IT_TEXTURE;
                filter_types |= 0x1u << (int)LLInventoryType.EType.IT_SNAPSHOT;
                filter_types |= 0x1u << (int)LLInventoryType.EType.IT_MATERIAL;
            }
            else if (mInventoryPickType == EPickInventoryType.PICK_TEXTURE)
            {
                filter_types |= 0x1u << (int)LLInventoryType.EType.IT_TEXTURE;
                filter_types |= 0x1u << (int)LLInventoryType.EType.IT_SNAPSHOT;
            }
            else if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL)
            {
                filter_types |= 0x1u << (int)LLInventoryType.EType.IT_MATERIAL;
            }

            mInventoryPanel.setFilterTypes(filter_types);
        }

        public void setLocalTextureEnabled(bool enabled)
        {
            mLocalTextureEnabled = enabled;
            if (!enabled && mModeIndex == 1)
            {
                mModeIndex = 0;
                onModeSelect();
            }
            Version++;
        }

        public void setBakeTextureEnabled(bool enabled)
        {
            bool changed = enabled != mBakeTextureEnabled;

            mBakeTextureEnabled = enabled;

            if (!mBakeTextureEnabled && mModeIndex == 2)
            {
                mModeIndex = 0;
            }

            if (changed && mBakeTextureEnabled && isBakedImageId(mImageAssetID))
            {
                if (mModeIndex != 2)
                {
                    mModeIndex = 2;
                }
            }
            onModeSelect();
        }

        public void setInventoryPickType(EPickInventoryType type)
        {
            mInventoryPickType = type;
            refreshInventoryFilter();

            if (mLabel.Length > 0)
            {
                mTitle = sPickTitle + mLabel;
            }
            else if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL)
            {
                mTitle = sPickMaterial;
            }
            else
            {
                mTitle = sPickTexture;
            }

            // refresh selection
            if (mImageAssetID.notNull() || mInventoryPickType == EPickInventoryType.PICK_MATERIAL)
            {
                mInventoryPanel.setSelection(findItemID(mImageAssetID, false));
            }
            Version++;
        }

        public void setImmediateFilterPermMask(uint mask)
        {
            mImmediateFilterPermMask = mask;
            mInventoryPanel.setFilterPermMask(mask);
            Version++;
        }

        // ---- drag and drop (handleDragAndDrop) ------------------------------------------------------------------------

        /// <summary>The drag and drop type of an inventory item (LLViewerAssetType::lookupDragAndDropType).</summary>
        public static int dragAndDropTypeOf(LLViewerInventoryItem item)
        {
            switch (item.getType())
            {
                case LLAssetType.EType.AT_TEXTURE: return DAD_TEXTURE;
                case LLAssetType.EType.AT_MESH: return DAD_MESH;
                case LLAssetType.EType.AT_MATERIAL: return DAD_MATERIAL;
                default: return 0;
            }
        }

        /// <summary>
        /// handleDragAndDrop for one cargo item: the acceptance (ACCEPT_YES_SINGLE / ACCEPT_NO); drop applies it.
        /// cargo_count: the drag's items (LLToolDragAndDrop refuses several for a single acceptor on drop).
        /// </summary>
        public int handleDragAndDrop(bool drop, LLViewerInventoryItem item, int cargo_count)
        {
            if (item == null)
            {
                return ACCEPT_NO;
            }
            int cargo_type = dragAndDropTypeOf(item);
            bool is_mesh = cargo_type == DAD_MESH;
            bool is_texture = cargo_type == DAD_TEXTURE;
            bool is_material = cargo_type == DAD_MATERIAL;

            bool allow_dnd;
            if (mInventoryPickType == EPickInventoryType.PICK_MATERIAL)
            {
                allow_dnd = is_material;
            }
            else if (mInventoryPickType == EPickInventoryType.PICK_TEXTURE)
            {
                allow_dnd = is_texture || is_mesh;
            }
            else
            {
                allow_dnd = is_texture || is_mesh || is_material;
            }

            if (!allow_dnd)
            {
                return ACCEPT_NO;
            }

            bool copy = item.allowCopyBy(agentID());
            bool mod = item.allowModifyBy(agentID());
            bool xfer = item.allowOperationBy(LLPermissionsFlags.PERM_TRANSFER, agentID());

            uint item_perm_mask = 0;
            if (copy) item_perm_mask |= LLPermissionsFlags.PERM_COPY;
            if (mod) item_perm_mask |= LLPermissionsFlags.PERM_MODIFY;
            if (xfer) item_perm_mask |= LLPermissionsFlags.PERM_TRANSFER;

            uint filter_perm_mask = mDnDFilterPermMask;
            if ((item_perm_mask & filter_perm_mask) != filter_perm_mask)
            {
                return ACCEPT_NO;
            }
            if (drop)
            {
                // LLToolDragAndDrop::dragOrDrop: several items for a single acceptor are refused
                if (cargo_count > 1)
                {
                    return ACCEPT_NO;
                }
                // <FS:Ansariel> FIRE-8298: Apply now checkbox has no effect
                setCanApply(true, true);
                setImageIDFromItem(item);
                commitIfImmediateSet();
            }
            return ACCEPT_YES_SINGLE;
        }
    }
}
