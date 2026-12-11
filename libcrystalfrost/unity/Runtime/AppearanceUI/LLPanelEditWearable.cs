// Part of libcrystalfrost.
// This library is derived from the Firestorm viewer (newview/llpaneleditwearable.cpp, llscrollingpanelparam.cpp,
// llscrollingpanelparambase.cpp) and is licensed under the GNU Lesser General Public License, version 2.1
// (see LICENSE in the package root).
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Character;
using CrystalFrost.Runtime.Inventory;
using CrystalFrost.Runtime.Outfits;
using CrystalFrost.Runtime.Teleport;
using CrystalFrost.Runtime.UI.Model;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.AppearanceUI
{
    /// <summary>LLEditWearableDictionary: subparts (camera targets, param groups, accordion tabs) and the picker
    /// controls of each wearable type, as llpaneleditwearable.cpp lists them.</summary>
    public static class LLEditWearableDictionary
    {
        public sealed class SubpartEntry
        {
            public string TargetJoint, EditGroup, ParamList, AccordionTab;
            public LLVector3 TargetOffset, CameraOffset;
            public LLCharacter.ESex Sex;
        }

        public sealed class PickerControlEntry
        {
            /// <summary>The texture's dictionary name (TEX_ without the prefix, lower case).</summary>
            public string Texture;
            public string ControlName;
            public LLUUID DefaultImageId;
            public bool AllowNoTexture;
        }

        public sealed class WearableEntry
        {
            public string Title, DescTitle, Panel;
            public PickerControlEntry[] ColorSwatches, TexturePickers;
            public SubpartEntry[] Subparts;
        }

        private static readonly Dictionary<LLWearableType.EType, WearableEntry> sWearables = new Dictionary<LLWearableType.EType, WearableEntry>();
        private static readonly LLUUID UNDEFINED = LLUUID.Parse("5748decc-f629-461c-9a36-a35a221fe21f");

        private static SubpartEntry S(string joint, string group, string list, string tab, float tx, float ty, float tz,
            float cx, float cy, float cz, LLCharacter.ESex sex = LLCharacter.ESex.SEX_BOTH) => new SubpartEntry
        {
            TargetJoint = joint, EditGroup = group, ParamList = list, AccordionTab = tab,
            TargetOffset = new LLVector3(tx, ty, tz), CameraOffset = new LLVector3(cx, cy, cz), Sex = sex,
        };

        private static PickerControlEntry C(string tex) => new PickerControlEntry { Texture = tex, ControlName = "Color/Tint" };

        // LLEditWearableDictionary::TextureCtrls (UIImgDefault*UUID: settings.xml defaults)
        private static PickerControlEntry T(string tex, string name, string def, bool allow_no_texture) =>
            new PickerControlEntry
            {
                Texture = tex, ControlName = name, AllowNoTexture = allow_no_texture,
                DefaultImageId = def == null ? LLUUID.Null : setting(def),
            };

        private static LLUUID setting(string name)
        {
            string s = OutfitAgentState.getString(name);
            if (!string.IsNullOrEmpty(s) && LLUUID.TryParse(s, out LLUUID id))
            {
                return id;
            }
            switch (name)
            {
                case "UIImgDefaultHairUUID": return LLUUID.Parse("7ca39b4c-bd19-4699-aff7-f93fd03d3e7b");
                case "UIImgDefaultEyesUUID": return LLUUID.Parse("6522e74d-1660-4e7f-b601-6f48c1659a77");
                default: return UNDEFINED;
            }
        }

        private static void W(LLWearableType.EType t, string title, string desc, string panel, PickerControlEntry[] colors,
            PickerControlEntry[] textures, params SubpartEntry[] subparts)
        {
            sWearables[t] = new WearableEntry
            {
                Title = title, DescTitle = desc, Panel = panel, ColorSwatches = colors, TexturePickers = textures, Subparts = subparts,
            };
        }

        static LLEditWearableDictionary()
        {
            var none = Array.Empty<PickerControlEntry>();
            // Subparts (the first listed is the default; camera target / offsets per subpart)
            SubpartEntry head(string g, string l, string t, LLCharacter.ESex sex = LLCharacter.ESex.SEX_BOTH) =>
                S("mHead", g, l, t, 0f, 0f, 0.05f, -0.5f, 0.05f, 0.07f, sex);
            SubpartEntry legs(string g, string l, string t) => S("mPelvis", g, l, t, 0f, 0f, -0.5f, -1.6f, 0.15f, -0.5f);
            SubpartEntry torso(string g, string l, string t) => S("mTorso", g, l, t, 0f, 0f, 0.3f, -1f, 0.15f, 0.3f);
            SubpartEntry phys(string g, string l, string t, float tz, LLCharacter.ESex sex) => S("mTorso", g, l, t, 0f, 0f, tz, 0f, 0f, 0f, sex);

            W(LLWearableType.EType.WT_SHAPE, "edit_shape_title", "shape_desc_text", "edit_shape_panel", none, none,
                S("mPelvis", "shape_body", "shape_body_param_list", "shape_body_tab", 0f, 0f, 0.1f, -2.5f, 0.5f, 0.8f),
                head("shape_head", "shape_head_param_list", "shape_head_tab"),
                head("shape_eyes", "shape_eyes_param_list", "shape_eyes_tab"),
                head("shape_ears", "shape_ears_param_list", "shape_ears_tab"),
                head("shape_nose", "shape_nose_param_list", "shape_nose_tab"),
                head("shape_mouth", "shape_mouth_param_list", "shape_mouth_tab"),
                head("shape_chin", "shape_chin_param_list", "shape_chin_tab"),
                torso("shape_torso", "shape_torso_param_list", "shape_torso_tab"),
                legs("shape_legs", "shape_legs_param_list", "shape_legs_tab"));
            W(LLWearableType.EType.WT_SKIN, "edit_skin_title", "skin_desc_text", "edit_skin_panel", none,
                new[] { T("head_bodypaint", "Head", null, true), T("upper_bodypaint", "Upper Body", null, true), T("lower_bodypaint", "Lower Body", null, true) },
                head("skin_color", "skin_color_param_list", "skin_color_tab"),
                head("skin_facedetail", "skin_face_param_list", "skin_face_tab"),
                head("skin_makeup", "skin_makeup_param_list", "skin_makeup_tab"),
                S("mPelvis", "skin_bodydetail", "skin_body_param_list", "skin_body_tab", 0f, 0f, -0.2f, -2.5f, 0.5f, 0.5f));
            W(LLWearableType.EType.WT_HAIR, "edit_hair_title", "hair_desc_text", "edit_hair_panel", none,
                new[] { T("hair", "Texture", "UIImgDefaultHairUUID", false) },
                S("mHead", "hair_color", "hair_color_param_list", "hair_color_tab", 0f, 0f, 0.10f, -0.4f, 0.05f, 0.10f),
                S("mHead", "hair_style", "hair_style_param_list", "hair_style_tab", 0f, 0f, 0.10f, -0.4f, 0.05f, 0.10f),
                head("hair_eyebrows", "hair_eyebrows_param_list", "hair_eyebrows_tab"),
                head("hair_facial", "hair_facial_param_list", "hair_facial_tab", LLCharacter.ESex.SEX_MALE));
            W(LLWearableType.EType.WT_EYES, "edit_eyes_title", "eyes_desc_text", "edit_eyes_panel", none,
                new[] { T("eyes_iris", "Iris", "UIImgDefaultEyesUUID", false) },
                head("eyes", "eyes_main_param_list", "eyes_main_tab"));
            W(LLWearableType.EType.WT_SHIRT, "edit_shirt_title", "shirt_desc_text", "edit_shirt_panel", new[] { C("upper_shirt") },
                new[] { T("upper_shirt", "Fabric", "UIImgDefaultShirtUUID", false) },
                torso("shirt", "shirt_main_param_list", "shirt_main_tab"));
            W(LLWearableType.EType.WT_PANTS, "edit_pants_title", "pants_desc_text", "edit_pants_panel", new[] { C("lower_pants") },
                new[] { T("lower_pants", "Fabric", "UIImgDefaultPantsUUID", false) },
                legs("pants", "pants_main_param_list", "pants_main_tab"));
            W(LLWearableType.EType.WT_SHOES, "edit_shoes_title", "shoes_desc_text", "edit_shoes_panel", new[] { C("lower_shoes") },
                new[] { T("lower_shoes", "Fabric", "UIImgDefaultShoesUUID", false) },
                legs("shoes", "shoes_main_param_list", "shoes_main_tab"));
            W(LLWearableType.EType.WT_SOCKS, "edit_socks_title", "socks_desc_text", "edit_socks_panel", new[] { C("lower_socks") },
                new[] { T("lower_socks", "Fabric", "UIImgDefaultSocksUUID", false) },
                legs("socks", "socks_main_param_list", "socks_main_tab"));
            W(LLWearableType.EType.WT_JACKET, "edit_jacket_title", "jacket_desc_text", "edit_jacket_panel", new[] { C("upper_jacket") },
                new[] { T("upper_jacket", "Upper Fabric", "UIImgDefaultJacketUUID", false), T("lower_jacket", "Lower Fabric", "UIImgDefaultJacketUUID", false) },
                S("mTorso", "jacket", "jacket_main_param_list", "jacket_main_tab", 0f, 0f, 0f, -2f, 0.1f, 0.3f));
            W(LLWearableType.EType.WT_GLOVES, "edit_gloves_title", "gloves_desc_text", "edit_gloves_panel", new[] { C("upper_gloves") },
                new[] { T("upper_gloves", "Fabric", "UIImgDefaultGlovesUUID", false) },
                S("mTorso", "gloves", "gloves_main_param_list", "gloves_main_tab", 0f, 0f, 0f, -1f, 0.15f, 0f));
            W(LLWearableType.EType.WT_UNDERSHIRT, "edit_undershirt_title", "undershirt_desc_text", "edit_undershirt_panel", new[] { C("upper_undershirt") },
                new[] { T("upper_undershirt", "Fabric", "UIImgDefaultUnderwearUUID", false) },
                torso("undershirt", "undershirt_main_param_list", "undershirt_main_tab"));
            W(LLWearableType.EType.WT_UNDERPANTS, "edit_underpants_title", "underpants_desc_text", "edit_underpants_panel", new[] { C("lower_underpants") },
                new[] { T("lower_underpants", "Fabric", "UIImgDefaultUnderwearUUID", false) },
                legs("underpants", "underpants_main_param_list", "underpants_main_tab"));
            W(LLWearableType.EType.WT_SKIRT, "edit_skirt_title", "skirt_desc_text", "edit_skirt_panel", new[] { C("skirt") },
                new[] { T("skirt", "Fabric", "UIImgDefaultSkirtUUID", false) },
                legs("skirt", "skirt_main_param_list", "skirt_main_tab"));
            W(LLWearableType.EType.WT_ALPHA, "edit_alpha_title", "alpha_desc_text", "edit_alpha_panel", none,
                new[]
                {
                    T("lower_alpha", "Lower Alpha", "UIImgDefaultAlphaUUID", true), T("upper_alpha", "Upper Alpha", "UIImgDefaultAlphaUUID", true),
                    T("head_alpha", "Head Alpha", "UIImgDefaultAlphaUUID", true), T("eyes_alpha", "Eye Alpha", "UIImgDefaultAlphaUUID", true),
                    T("hair_alpha", "Hair Alpha", "UIImgDefaultAlphaUUID", true),
                },
                S("mPelvis", "alpha", "", "", 0f, 0f, 0.1f, -2.5f, 0.5f, 0.8f));
            W(LLWearableType.EType.WT_TATTOO, "edit_tattoo_title", "tattoo_desc_text", "edit_tattoo_panel", new[] { C("head_tattoo") },
                new[] { T("lower_tattoo", "Lower Tattoo", null, true), T("upper_tattoo", "Upper Tattoo", null, true), T("head_tattoo", "Head Tattoo", null, true) },
                S("mPelvis", "tattoo", "", "", 0f, 0f, 0.1f, -2.5f, 0.5f, 0.8f));
            W(LLWearableType.EType.WT_UNIVERSAL, "edit_universal_title", "universal_desc_text", "edit_universal_panel", new[] { C("head_universal_tattoo") },
                new[]
                {
                    T("head_universal_tattoo", "Head Universal Tattoo", null, true), T("upper_universal_tattoo", "Upper Universal Tattoo", null, true),
                    T("lower_universal_tattoo", "Lower Universal Tattoo", null, true), T("skirt_tattoo", "Skirt Tattoo", null, true),
                    T("hair_tattoo", "Hair Tattoo", null, true), T("eyes_tattoo", "Eyes Tattoo", null, true),
                    T("left_arm_tattoo", "Left Arm Tattoo", null, true), T("left_leg_tattoo", "Left Leg Tattoo", null, true),
                    T("aux1_tattoo", "Aux1 Tattoo", null, true), T("aux2_tattoo", "Aux2 Tattoo", null, true), T("aux3_tattoo", "Aux3 Tattoo", null, true),
                },
                S("mPelvis", "universal", "", "", 0f, 0f, 0.1f, -2.5f, 0.5f, 0.8f));
            W(LLWearableType.EType.WT_PHYSICS, "edit_physics_title", "physics_desc_text", "edit_physics_panel", none, none,
                phys("physics_breasts_updown", "physics_breasts_updown_param_list", "physics_breasts_updown_tab", 0.3f, LLCharacter.ESex.SEX_FEMALE),
                phys("physics_breasts_inout", "physics_breasts_inout_param_list", "physics_breasts_inout_tab", 0.3f, LLCharacter.ESex.SEX_FEMALE),
                phys("physics_breasts_leftright", "physics_breasts_leftright_param_list", "physics_breasts_leftright_tab", 0.3f, LLCharacter.ESex.SEX_FEMALE),
                phys("physics_belly_updown", "physics_belly_updown_param_list", "physics_belly_tab", 0.3f, LLCharacter.ESex.SEX_BOTH),
                phys("physics_butt_updown", "physics_butt_updown_param_list", "physics_butt_tab", 0.3f, LLCharacter.ESex.SEX_BOTH),
                phys("physics_butt_leftright", "physics_butt_leftright_param_list", "physics_butt_leftright_tab", 0f, LLCharacter.ESex.SEX_BOTH),
                phys("physics_advanced", "physics_advanced_param_list", "physics_advanced_tab", 0f, LLCharacter.ESex.SEX_BOTH));
        }

        public static WearableEntry getWearable(LLWearableType.EType type) =>
            sWearables.TryGetValue(type, out WearableEntry e) ? e : null;

        public static IEnumerable<KeyValuePair<LLWearableType.EType, WearableEntry>> All => sWearables;
    }

    /// <summary>
    /// One wearable type's sub panel (panel_edit_shirt.xml ...): its accordion of LLScrollingPanelParam rows (list per
    /// subpart, "&lt;param_list&gt;"), colour swatches, texture pickers and (alpha) invisibility check boxes. Each is a
    /// model of its own so that the repeated control names ("Fabric", "Color/Tint") bind inside their panel.
    /// </summary>
    public sealed class LLEditWearableSubpanel : XuiPanelModel
    {
        public readonly LLWearableType.EType Type;
        public readonly LLEditWearableDictionary.WearableEntry Entry;
        private readonly LLPanelEditWearable mOwner;

        public LLEditWearableSubpanel(LLPanelEditWearable owner, LLWearableType.EType type, LLEditWearableDictionary.WearableEntry entry)
            : base(entry.Panel)
        {
            mOwner = owner;
            Type = type;
            Entry = entry;
        }

        protected override void onButton(string name) => mOwner.onSubpanelButton(this, name);
        protected override void onCommitBool(string name, bool value) => mOwner.onSubpanelCheck(this, name, value);
        protected override void onAction(string action, JsonValue fields) => mOwner.onSubpanelAction(this, action, fields);
        protected override void onIdle() => mOwner.onSubpanelIdle(this);
    }

    /// <summary>
    /// LLPanelEditWearable (panel_edit_wearable.xml, "panel_edit_wearable"): the wearable editor. Param rows are list
    /// rows: id = the param id; cols label/min_label/max_label; "value" = slider percent (0..100); "hint" (thumbnails
    /// shown: FSAppearanceShowHints, never physics) with the hint camera (joint, distance, angle, elevation,
    /// min/max weight). Input actions on a sub panel: "param_slider" {list,row,value}, "hint_down" / "hint_up"
    /// {list,row,which:"min"|"max"}, "tab_expanded" {tab,expanded}, "swatch" {name}, "texture" {name}.
    /// </summary>
    public sealed class LLPanelEditWearable : XuiPanelModel
    {
        public const string Name = "panel_edit_wearable";
        private const float PARAM_STEP_TIME_THRESHOLD = 0.25f;
        private const float FULL_BLEND_TIME = 2f;
        private static readonly LLUUID IMG_INVISIBLE = LLUUID.Parse("3a367d1c-bef1-6d43-7595-e88c1e3aadb3");

        private readonly LLSidepanelAppearance mParent;
        private readonly XuiNode mXui;
        private readonly XuiNode mShapeXui;
        private readonly Dictionary<LLWearableType.EType, LLEditWearableSubpanel> mPanels = new Dictionary<LLWearableType.EType, LLEditWearableSubpanel>();
        private LLViewerWearable mWearablePtr;
        private LLViewerInventoryItem mWearableItem;
        private readonly Dictionary<LLWearableType.EType, int> mLastShownSubpartIndex = new Dictionary<LLWearableType.EType, int>();
        private readonly Dictionary<int, LLUUID> mPreviousAlphaTexture = new Dictionary<int, LLUUID>();
        private string mNameText = "";
        private bool mWasDirty;
        private bool mPanelVisible;
        private string mLastHeight;

        // the held hint button (LLScrollingPanelParam's mMouseDownTimer / mLastHeldTime)
        private LLEditWearableSubpanel mHeldPanel;
        private string mHeldList;
        private int mHeldParam;
        private bool mHeldMax;
        private bool mHeldActive;
        private readonly LLTimer mMouseDownTimer = new LLTimer();
        private float mLastHeldTime;

        // the alpha check boxes (configureAlphaCheckbox)
        private static readonly (string check, string tex)[] AlphaChecks =
        {
            ("lower alpha texture invisible", "lower_alpha"), ("upper alpha texture invisible", "upper_alpha"),
            ("head alpha texture invisible", "head_alpha"), ("eye alpha texture invisible", "eyes_alpha"),
            ("hair alpha texture invisible", "hair_alpha"),
        };

        public LLPanelEditWearable(LLSidepanelAppearance parent) : base(Name)
        {
            mParent = parent;
            mXui = XuiFiles.Get("panel_edit_wearable.xml");
            mShapeXui = XuiFiles.Get("panel_edit_shape.xml");
            foreach (KeyValuePair<LLWearableType.EType, LLEditWearableDictionary.WearableEntry> kv in LLEditWearableDictionary.All)
            {
                mPanels[kv.Key] = AddChild(new LLEditWearableSubpanel(this, kv.Key, kv.Value));
            }
            LLAppearanceService.requestParamTable();
            postBuild();
        }

        internal void dispose() { }

        private string getString(string name) => mXui?.String(name, name) ?? name;
        private LLAvatarAppearanceSelf Avatar => LLAppearanceService.Self;

        // LLPanelEditWearable::postBuild: every sub panel hidden; the sex radio / icons for the shape only
        private void postBuild()
        {
            foreach (LLEditWearableSubpanel p in mPanels.Values)
            {
                setVisible(p.RootName, false);
            }
            // the import button: LLPanelEditWearable::onClickedImportBtn (XML import) is not ported
        }

        public LLViewerWearable getWearable() => mWearablePtr;

        public void setPanelVisible(bool visible)
        {
            mPanelVisible = visible;
            // LLPanelEditWearable::setVisible(false): showWearable(mWearablePtr, false)
            if (!visible)
            {
                showWearable(mWearablePtr, false, false);
            }
        }

        /// <summary>LLPanelEditWearable::setWearable.</summary>
        public void setWearable(LLViewerWearable wearable, bool disable_camera_switch)
        {
            showWearable(mWearablePtr, false, disable_camera_switch);
            mWearablePtr = wearable;
            showWearable(mWearablePtr, true, disable_camera_switch);
        }

        private bool getIndex(out int index)
        {
            index = 0;
            return mWearablePtr != null && LLAgentWearables.gAgentWearables.getWearableIndex(mWearablePtr, out index);
        }

        /// <summary>LLPanelEditWearable::isDirty.</summary>
        public bool isDirty()
        {
            if (mWearablePtr == null)
            {
                return false;
            }
            return mWearablePtr.isDirty(Avatar) || (mWearableItem != null && mWearableItem.getName() != mNameText);
        }

        // ---- input -----------------------------------------------------------------------------------------------------

        protected override void onButton(string name)
        {
            switch (name)
            {
                case "back_btn":
                    // onBackButtonClicked, then the sidepanel's showOutfitEditPanel (the back button's commit)
                    if (isDirty())
                    {
                        LLAppearanceMgr.instance().setOutfitDirty(true);
                    }
                    mParent.showOutfitEditPanel();
                    break;
                case "revert_button":
                    revertChanges();
                    break;
                case "save_as_button":
                    onSaveAsButtonClicked();
                    break;
            }
        }

        protected override void onEdit(string name, string text)
        {
            if (name == "description")
            {
                mNameText = text ?? "";
            }
        }

        protected override void onCommitText(string name, string text) => onEdit(name, text);

        protected override void onCommitIndex(string name, int index, string value)
        {
            if (name == "sex_radio")
            {
                // AvatarSex: 0 female, 1 male (the radio's control_name), then onCommitSexChange
                OutfitAgentStateSettings.setU32("AvatarSex", (uint)index);
                onCommitSexChange(index == 1);
            }
        }

        protected override void onAction(string action, JsonValue fields)
        {
            if (action == "link" && fields["url"].AsString().Contains("metricsystem"))
            {
                // LLUrlAction "metricsystem": HeightUnits toggled, then changeHeightUnits
                bool meters = !OutfitAgentState.getBOOL("HeightUnits", true);
                OutfitAgentStateSettings.setBOOL("HeightUnits", meters);
                mHeightUnitsOverride = meters;
                mLastHeight = null;
            }
        }

        private bool? mHeightUnitsOverride;
        private bool heightUnitsMeters => mHeightUnitsOverride ?? OutfitAgentState.getBOOL("HeightUnits", true);

        private void onSaveAsButtonClicked()
        {
            AppearanceFloater.Host?.notify("SaveWearableAs", AppearanceFloater.Args("DESC", mNameText), saveAsCallback);
        }

        private void saveAsCallback(int option, string text)
        {
            if (option == 0)
            {
                string wearable_name = (text ?? "").Trim();
                if (wearable_name.Length > 0)
                {
                    mNameText = wearable_name;
                    setText("description", wearable_name);
                    saveChanges(true);
                }
            }
        }

        private void onCommitSexChange(bool is_new_sex_male)
        {
            if (!OutfitAgentState.isAgentAvatarValid || mWearablePtr == null || Avatar == null)
            {
                return;
            }
            LLWearableType.EType type = mWearablePtr.getType();
            if (!getIndex(out int index) || !LLAgentWearables.gAgentWearables.isWearableModifiable(type, index))
            {
                return;
            }
            LLVisualParam param = Avatar.getVisualParam("male");
            if (param == null)
            {
                return;
            }
            // wearable->setVisualParamWeight(male), param->setWeight, updateSexDependentLayerSets, updateVisualParams
            LLAppearanceService.setParamWeight(type, index, param.getID(), is_new_sex_male ? 1f : 0f);
            Avatar.setParamWeight(param, is_new_sex_male ? 1f : 0f, false);
            Avatar.updateVisualParams();
            showWearable(mWearablePtr, true, true);
            updateScrollingPanelUI();
        }

        // ---- sub panel input ---------------------------------------------------------------------------------------

        internal void onSubpanelButton(LLEditWearableSubpanel p, string name)
        {
            // a swatch or texture control clicked: the picker opens (LLColorSwatchCtrl / LLTextureCtrl::showPicker)
            foreach (LLEditWearableDictionary.PickerControlEntry e in p.Entry.ColorSwatches)
            {
                if (e.ControlName == name)
                {
                    openColorPicker(p, e);
                    return;
                }
            }
            foreach (LLEditWearableDictionary.PickerControlEntry e in p.Entry.TexturePickers)
            {
                if (e.ControlName == name)
                {
                    openTexturePicker(p, e);
                    return;
                }
            }
        }

        internal void onSubpanelAction(LLEditWearableSubpanel p, string action, JsonValue f)
        {
            switch (action)
            {
                case "swatch":
                case "texture":
                    onSubpanelButton(p, f["name"].AsString());
                    break;
                case "param_slider":
                    onSliderMoved(f["row"].AsInt(), (float)f["value"].AsDouble());
                    break;
                case "hint_down":
                    onHintMouseDown(p, f["list"].AsString(), f["row"].AsInt(), f["which"].AsString() == "max");
                    break;
                case "hint_up":
                    onHintMouseUp(f["row"].AsInt(), f["which"].AsString() == "max");
                    break;
                case "tab_expanded":
                    onTabExpandedCollapsed(p, f["tab"].AsString(), f["expanded"].AsBool());
                    break;
            }
        }

        internal void onSubpanelCheck(LLEditWearableSubpanel p, string name, bool value)
        {
            foreach ((string check, string tex) in AlphaChecks)
            {
                if (check == name)
                {
                    onInvisibilityCommit(value, teOf(tex));
                    return;
                }
            }
        }

        internal void onSubpanelIdle(LLEditWearableSubpanel p)
        {
            if (mHeldPanel == p)
            {
                onHintHeldDown();
            }
        }

        // ---- draw / verbs ----------------------------------------------------------------------------------------------

        protected override void onIdle()
        {
            if (mWearablePtr == null || !mPanelVisible)
            {
                return;
            }
            // LLPanelEditWearable::draw: updateVerbs, the shape's avatar height
            updateVerbs();
            if (mWearablePtr.getType() == LLWearableType.EType.WT_SHAPE)
            {
                updateTypeSpecificControls(LLWearableType.EType.WT_SHAPE);
            }
        }

        private void updateVerbs()
        {
            bool can_copy = mWearableItem != null && mWearableItem.allowCopyBy(LLInventoryModel.gInventory.getAgentID());
            bool is_dirty = isDirty();
            setEnabled("revert_button", is_dirty);
            setEnabled("save_as_button", is_dirty && can_copy);
            setEnabled("import_btn", false);
            if (OutfitAgentState.isAgentAvatarValid && Avatar != null)
            {
                // gSavedSettings AvatarSex follows the avatar (the radio shows it)
                setIndex("sex_radio", Avatar.getSex() == LLCharacter.ESex.SEX_MALE ? 1 : 0);
            }
            if (mWasDirty != is_dirty)
            {
                // the back button's label: "Back" text shows only while dirty (mBackBtnLabel)
                setLabel("back_btn", is_dirty ? (mXui?.Find("back_btn")?.Get("label", "Save") ?? "Save") : "");
                mWasDirty = is_dirty;
            }
        }

        // ---- show / hide -----------------------------------------------------------------------------------------------

        /// <summary>LLPanelEditWearable::showWearable.</summary>
        private void showWearable(LLViewerWearable wearable, bool show, bool disable_camera_switch)
        {
            if (wearable == null)
            {
                return;
            }
            mWearableItem = LLInventoryModel.gInventory.getItem(mWearablePtr.getItemID());
            LLWearableType.EType type = wearable.getType();
            LLEditWearableDictionary.WearableEntry wearable_entry = LLEditWearableDictionary.getWearable(type);
            if (wearable_entry == null || !mPanels.TryGetValue(type, out LLEditWearableSubpanel targetPanel))
            {
                OutfitService.LogWarning("showWearable with an invalid wearable type " + type);
                return;
            }
            string title = getString(wearable_entry.Title);
            string description_title = getString(wearable_entry.DescTitle);

            foreach (LLEditWearableDictionary.PickerControlEntry e in wearable_entry.ColorSwatches)
            {
                targetPanel.setEnabled(e.ControlName, show);
            }
            foreach (LLEditWearableDictionary.PickerControlEntry e in wearable_entry.TexturePickers)
            {
                targetPanel.setEnabled(e.ControlName, show);
            }
            setVisible(targetPanel.RootName, show);
            toggleTypeSpecificControls(type);
            updateTypeSpecificControls(type);

            if (!show)
            {
                AppearanceFloater.Pickers?.close(targetPanel.RootName);
                return;
            }
            setText("edit_wearable_title", title);
            setToolTip("edit_wearable_title", title);
            setText("description_text", description_title);
            mNameText = mWearableItem?.getName() ?? "";
            setText("description", mNameText);
            updatePanelPickerControls(type);

            for (int index = 0; index < wearable_entry.Subparts.Length; index++)
            {
                LLEditWearableDictionary.SubpartEntry subpart_entry = wearable_entry.Subparts[index];
                if (subpart_entry.ParamList.Length == 0 || subpart_entry.AccordionTab.Length == 0)
                {
                    continue;
                }
                if (Avatar == null || (Avatar.getSex() & subpart_entry.Sex) == 0)
                {
                    targetPanel.setVisible(subpart_entry.AccordionTab, false);
                    continue;
                }
                targetPanel.setVisible(subpart_entry.AccordionTab, true);
                buildParamList(targetPanel, subpart_entry, getSortedParams(subpart_entry.EditGroup));
            }
            updateScrollingPanelUI();
            if (!disable_camera_switch)
            {
                showDefaultSubpart();
            }
            updateVerbs();
        }

        /// <summary>LLPanelEditWearable::getSortedParams: tweakable, this edit group, the avatar's sex; by -display order.</summary>
        private List<LLVisualParam> getSortedParams(string edit_group)
        {
            var list = new List<LLVisualParam>();
            if (mWearablePtr == null || Avatar == null)
            {
                return list;
            }
            LLCharacter.ESex avatar_sex = Avatar.getSex();
            var all = new List<LLVisualParam>();
            mWearablePtr.getVisualParams(all);
            foreach (LLVisualParam param in all)
            {
                LLVisualParamTableInfo info = param.getInfo();
                if (param.getID() == -1 || !param.isTweakable() || info == null || info.mEditGroup != edit_group
                    || (param.getSex() & avatar_sex) == 0)
                {
                    continue;
                }
                list.Add(param);
            }
            // value_map_t keyed by -display order (a std::map: ascending key = descending display order)
            list.Sort((a, b) => (-a.getInfo().mEditGroupDisplayOrder).CompareTo(-b.getInfo().mEditGroupDisplayOrder));
            return list;
        }

        /// <summary>LLPanelEditWearable::buildParamList: LLScrollingPanelParam (hints) or LLScrollingPanelParamBase rows.</summary>
        private void buildParamList(LLEditWearableSubpanel panel, LLEditWearableDictionary.SubpartEntry subpart, List<LLVisualParam> sorted_params)
        {
            bool show_hints = OutfitAgentState.getBOOL("FSAppearanceShowHints", true);
            bool use_hints = show_hints && mWearablePtr.getType() != LLWearableType.EType.WT_PHYSICS;
            var rows = new List<JsonValue>();
            foreach (LLVisualParam param in sorted_params)
            {
                LLVisualParamTableInfo info = param.getInfo();
                JsonValue r = Row(param.getID().ToString(),
                    "label", AppearanceFloater.Trans(info.mDisplayName ?? info.mLabel),
                    "min_label", AppearanceFloater.Trans(info.mMinLabel),
                    "max_label", AppearanceFloater.Trans(info.mMaxLabel));
                r.Set("value", weightToPercent(param, mWearablePtr.getVisualParamWeight(param.getID())));
                r.Set("enabled", true);
                r.Set("hint", use_hints);
                if (use_hints)
                {
                    // LLVisualParamHint: the hint camera (target joint, the param's camera distance / angle / elevation)
                    r.Set("joint", subpart.TargetJoint);
                    r.Set("cam_dist", info.mCamDist);
                    r.Set("cam_angle", info.mCamAngle);
                    r.Set("cam_elevation", info.mCamElevation);
                    r.Set("min_weight", param.getMinWeight());
                    r.Set("max_weight", param.getMaxWeight());
                }
                rows.Add(r);
            }
            panel.setRows(subpart.ParamList, rows);
        }

        private static float weightToPercent(LLVisualParam param, float weight) =>
            (weight - param.getMinWeight()) / (param.getMaxWeight() - param.getMinWeight()) * 100f;

        private static float percentToWeight(LLVisualParam param, float percent) =>
            percent / 100f * (param.getMaxWeight() - param.getMinWeight()) + param.getMinWeight();

        /// <summary>LLPanelEditWearable::updateScrollingPanelUI: every row's slider from the wearable (updatePanel).</summary>
        private void updateScrollingPanelUI()
        {
            if (mWearablePtr == null || mWearablePtr.getItemID().isNull() || !mPanels.TryGetValue(mWearablePtr.getType(), out LLEditWearableSubpanel panel))
            {
                return;
            }
            bool allow_modify = getIndex(out int index) && LLAgentWearables.gAgentWearables.isWearableModifiable(mWearablePtr.getType(), index);
            foreach (LLEditWearableDictionary.SubpartEntry sp in panel.Entry.Subparts)
            {
                if (sp.ParamList.Length == 0)
                {
                    continue;
                }
                IReadOnlyList<JsonValue> rows = panel.getRows(sp.ParamList);
                var updated = new List<JsonValue>(rows.Count);
                foreach (JsonValue r in rows)
                {
                    int id = r["id"].AsInt();
                    LLVisualParam param = mWearablePtr.getVisualParam(id);
                    if (param != null)
                    {
                        r.Set("value", weightToPercent(param, mWearablePtr.getVisualParamWeight(id)));
                    }
                    r.Set("enabled", allow_modify);
                    updated.Add(r);
                }
                panel.setRows(sp.ParamList, updated);
            }
        }

        private void setRowValue(int param_id, float percent)
        {
            if (mWearablePtr == null || !mPanels.TryGetValue(mWearablePtr.getType(), out LLEditWearableSubpanel panel))
            {
                return;
            }
            foreach (LLEditWearableDictionary.SubpartEntry sp in panel.Entry.Subparts)
            {
                if (sp.ParamList.Length == 0)
                {
                    continue;
                }
                IReadOnlyList<JsonValue> rows = panel.getRows(sp.ParamList);
                for (int i = 0; i < rows.Count; i++)
                {
                    if (rows[i]["id"].AsInt() == param_id)
                    {
                        var updated = new List<JsonValue>(rows);
                        updated[i].Set("value", percent);
                        panel.setRows(sp.ParamList, updated);
                        return;
                    }
                }
            }
        }

        // ---- LLScrollingPanelParam(Base) ---------------------------------------------------------------------------

        /// <summary>LLScrollingPanelParamBase::onSliderMoved.</summary>
        private void onSliderMoved(int param_id, float percent)
        {
            if (mWearablePtr == null || !getIndex(out int index))
            {
                return;
            }
            LLVisualParam param = mWearablePtr.getVisualParam(param_id);
            if (param == null)
            {
                return;
            }
            float current_weight = mWearablePtr.getVisualParamWeight(param_id);
            float new_weight = percentToWeight(param, percent);
            if (current_weight != new_weight)
            {
                LLAppearanceService.setParamWeight(mWearablePtr.getType(), index, param_id, new_weight);
            }
        }

        /// <summary>LLScrollingPanelParam::onHintMouseDown: the timer starts when the hint's weight isn't reached.</summary>
        private void onHintMouseDown(LLEditWearableSubpanel panel, string list, int param_id, bool max)
        {
            LLVisualParam param = mWearablePtr?.getVisualParam(param_id);
            if (param == null)
            {
                return;
            }
            mHeldPanel = panel;
            mHeldList = list;
            mHeldParam = param_id;
            mHeldMax = max;
            mHeldActive = false;
            float hint_weight = max ? param.getMaxWeight() : param.getMinWeight();
            // if we have maxed out on this morph, we shouldn't be able to click it
            if (hint_weight != mWearablePtr.getVisualParamWeight(param_id))
            {
                mMouseDownTimer.start();
                mLastHeldTime = 0f;
            }
        }

        /// <summary>LLScrollingPanelParam::onHintHeldDown (after the held-down delay, every frame).</summary>
        private void onHintHeldDown()
        {
            if (mWearablePtr == null || mMouseDownTimer.getElapsedTimeF32() < PARAM_STEP_TIME_THRESHOLD || !getIndex(out int index))
            {
                return;
            }
            mHeldActive = true;
            LLVisualParam param = mWearablePtr.getVisualParam(mHeldParam);
            if (param == null)
            {
                return;
            }
            float hint_weight = mHeldMax ? param.getMaxWeight() : param.getMinWeight();
            float current_weight = mWearablePtr.getVisualParamWeight(mHeldParam);
            if (current_weight == hint_weight)
            {
                return;
            }
            float elapsed_time = mMouseDownTimer.getElapsedTimeF32() - mLastHeldTime;
            mLastHeldTime += elapsed_time;
            float new_weight = current_weight > hint_weight
                ? current_weight - elapsed_time / FULL_BLEND_TIME
                : current_weight + elapsed_time / FULL_BLEND_TIME;
            // Make sure we're not taking the slider out of bounds
            float new_percent = weightToPercent(param, new_weight);
            if (0f < new_percent && new_percent < 100f)
            {
                LLAppearanceService.setParamWeight(mWearablePtr.getType(), index, mHeldParam, new_weight);
                setRowValue(mHeldParam, new_percent);
            }
        }

        /// <summary>LLScrollingPanelParam::onHintMinMouseUp / onHintMaxMouseUp: a short click steps a tenth of the range.</summary>
        private void onHintMouseUp(int param_id, bool max)
        {
            float elapsed_time = mMouseDownTimer.getElapsedTimeF32();
            bool was_held = mHeldActive;
            mHeldPanel = null;
            mHeldActive = false;
            if (mWearablePtr == null || !OutfitAgentState.isAgentAvatarValid || !getIndex(out int index))
            {
                return;
            }
            LLVisualParam param = mWearablePtr.getVisualParam(param_id);
            if (param == null || was_held || elapsed_time >= PARAM_STEP_TIME_THRESHOLD)
            {
                return;
            }
            float current_weight = mWearablePtr.getVisualParamWeight(param_id);
            float range = param.getMaxWeight() - param.getMinWeight();
            float new_weight = max ? current_weight + range / 10f : current_weight - range / 10f;
            float new_percent = weightToPercent(param, new_weight);
            if (0f < new_percent && new_percent < 100f)
            {
                LLAppearanceService.setParamWeight(mWearablePtr.getType(), index, param_id, new_weight);
                setRowValue(param_id, new_percent);
            }
        }

        // ---- camera ------------------------------------------------------------------------------------------------

        public void showDefaultSubpart()
        {
            if (mWearablePtr == null)
            {
                return;
            }
            changeCamera(mLastShownSubpartIndex.TryGetValue(mWearablePtr.getType(), out int i) ? i : 0);
        }

        private void onTabExpandedCollapsed(LLEditWearableSubpanel panel, string tab, bool expanded)
        {
            if (mWearablePtr == null || !OutfitAgentState.cameraCustomizeAvatar || !expanded)
            {
                return;
            }
            LLEditWearableDictionary.SubpartEntry[] subparts = panel.Entry.Subparts;
            for (int i = 0; i < subparts.Length; i++)
            {
                if (subparts[i].AccordionTab == tab)
                {
                    mLastShownSubpartIndex[mWearablePtr.getType()] = i;
                    changeCamera(i);
                    return;
                }
            }
        }

        /// <summary>LLPanelEditWearable::changeCamera: gMorphView's target and offsets; the library moves the camera.</summary>
        private void changeCamera(int subpart)
        {
            if (mWearablePtr == null || LLWearableType.getDisableCameraSwitch(mWearablePtr.getType()))
            {
                return;
            }
            LLEditWearableDictionary.WearableEntry wearable_entry = LLEditWearableDictionary.getWearable(mWearablePtr.getType());
            if (wearable_entry == null || subpart < 0 || subpart >= wearable_entry.Subparts.Length)
            {
                return;
            }
            LLEditWearableDictionary.SubpartEntry e = wearable_entry.Subparts[subpart];
            if (OutfitAgentState.getBOOL("AppearanceCameraMovement", true))
            {
                LLAppearanceService.morphCamera(e.TargetJoint, e.TargetOffset, e.CameraOffset);
            }
        }

        // ---- type specific -----------------------------------------------------------------------------------------

        private void toggleTypeSpecificControls(LLWearableType.EType type)
        {
            bool is_shape = type == LLWearableType.EType.WT_SHAPE;
            setVisible("sex_radio", is_shape);
            setVisible("female_icon", is_shape);
            setVisible("male_icon", is_shape);
        }

        private void updateTypeSpecificControls(LLWearableType.EType type)
        {
            const float ONE_FOOT = 0.3048f;
            if (type == LLWearableType.EType.WT_SHAPE && mPanels.TryGetValue(type, out LLEditWearableSubpanel shape))
            {
                float new_size = (AppearanceFloater.Host?.avatarBodySizeZ() ?? 0f) + 0.195f;
                bool meters = heightUnitsMeters;
                if (!meters)
                {
                    new_size /= ONE_FOOT;
                }
                string metric1 = mShapeXui?.String(meters ? "meters" : "feet", meters ? "Meters" : "Feet");
                string metric2 = mShapeXui?.String(meters ? "feet" : "meters", meters ? "Feet" : "Meters");
                // updateAvatarHeightLabel: "Height: " + "[HEIGHT] [METRIC1]" + " / " + the other unit's link
                string text = (mShapeXui?.String("height", "Height:") ?? "Height:") + " " + new_size.ToString("0.00",
                    System.Globalization.CultureInfo.InvariantCulture) + " " + metric1 + " / [secondlife:///app/metricsystem " + metric2 + "]";
                if (text != mLastHeight)
                {
                    mLastHeight = text;
                    shape.setText("avatar_height", text);
                }
            }
            if (type == LLWearableType.EType.WT_ALPHA)
            {
                updateAlphaCheckboxes();
                initPreviousAlphaTextures();
            }
        }

        private int teOf(string tex) => Avatar?.getDictionary()?.indexOf(tex) ?? -1;

        private void updatePanelPickerControls(LLWearableType.EType type)
        {
            if (!mPanels.TryGetValue(type, out LLEditWearableSubpanel panel) || mWearablePtr == null)
            {
                return;
            }
            bool is_modifiable = mWearableItem != null && mWearableItem.allowModifyBy(LLInventoryModel.gInventory.getAgentID());
            foreach (LLEditWearableDictionary.PickerControlEntry e in panel.Entry.ColorSwatches)
            {
                panel.setEnabled(e.ControlName, is_modifiable);
                if (is_modifiable)
                {
                    // update_color_swatch_ctrl: the wearable's clothes colour
                    float[] c = mWearablePtr.getClothesColor(teOf(e.Texture));
                    panel.setColor(e.ControlName, c[0], c[1], c[2], c[3]);
                }
            }
            foreach (LLEditWearableDictionary.PickerControlEntry e in panel.Entry.TexturePickers)
            {
                panel.setEnabled(e.ControlName, is_modifiable);
                if (is_modifiable)
                {
                    // update_texture_ctrl: the local texture's id (IMG_DEFAULT_AVATAR shows as the default)
                    LLLocalTextureObject lto = mWearablePtr.getLocalTextureObject(teOf(e.Texture));
                    LLUUID new_id = lto?.getID() ?? LLUUID.Null;
                    if (new_id == LLViewerWearable.IMG_DEFAULT_AVATAR)
                    {
                        new_id = LLUUID.Null;
                    }
                    panel.setImage(e.ControlName, new_id.ToString());
                }
            }
        }

        private void openColorPicker(LLEditWearableSubpanel panel, LLEditWearableDictionary.PickerControlEntry e)
        {
            if (mWearablePtr == null || AppearanceFloater.Pickers == null)
            {
                return;
            }
            int te = teOf(e.Texture);
            float[] original = mWearablePtr.getClothesColor(te);
            string owner = panel.RootName + "/" + e.ControlName;
            AppearanceFloater.Pickers.openColor(owner, original,
                c => onColorSwatchCommit(panel, e, c),
                c => onColorSwatchCommit(panel, e, c),
                () => onColorSwatchCommit(panel, e, original));
        }

        /// <summary>LLPanelEditWearable::onColorSwatchCommit: the three colour params of the texture.</summary>
        private void onColorSwatchCommit(LLEditWearableSubpanel panel, LLEditWearableDictionary.PickerControlEntry e, float[] new_color)
        {
            if (mWearablePtr == null || Avatar == null || !getIndex(out int index))
            {
                return;
            }
            int te = teOf(e.Texture);
            float[] old_color = mWearablePtr.getClothesColor(te);
            if (old_color[0] == new_color[0] && old_color[1] == new_color[1] && old_color[2] == new_color[2])
            {
                return;
            }
            int[] ids = new int[3];
            if (Avatar.getDictionary().teToColorParams(te, ids))
            {
                for (int i = 0; i < 3; i++)
                {
                    LLAppearanceService.setParamWeight(mWearablePtr.getType(), index, ids[i], new_color[i]);
                }
            }
            panel.setColor(e.ControlName, new_color[0], new_color[1], new_color[2], 1f);
        }

        private void openTexturePicker(LLEditWearableSubpanel panel, LLEditWearableDictionary.PickerControlEntry e)
        {
            if (mWearablePtr == null || AppearanceFloater.Pickers == null)
            {
                return;
            }
            int te = teOf(e.Texture);
            LLUUID original = mWearablePtr.getLocalTextureObject(te)?.getID() ?? LLUUID.Null;
            string owner = panel.RootName + "/" + e.ControlName;
            AppearanceFloater.Pickers.openTexture(owner, original, e.DefaultImageId, e.AllowNoTexture,
                id => onTexturePickerCommit(panel, e, id),
                id => onTexturePickerCommit(panel, e, id),
                () => onTexturePickerCommit(panel, e, original));
        }

        /// <summary>LLPanelEditWearable::onTexturePickerCommit.</summary>
        private void onTexturePickerCommit(LLEditWearableSubpanel panel, LLEditWearableDictionary.PickerControlEntry e, LLUUID image)
        {
            if (mWearablePtr == null || !getIndex(out int index))
            {
                return;
            }
            if (image.isNull())
            {
                // "no texture": the control's default (an allow-no-texture control's null is IMG_DEFAULT_AVATAR)
                image = e.DefaultImageId.notNull() ? e.DefaultImageId : LLViewerWearable.IMG_DEFAULT_AVATAR;
            }
            LLAppearanceService.setTexture(mWearablePtr.getType(), index, teOf(e.Texture), image);
            panel.setImage(e.ControlName, image.ToString());
            if (mWearablePtr.getType() == LLWearableType.EType.WT_ALPHA)
            {
                updateAlphaCheckboxes();
            }
        }

        // ---- alpha -------------------------------------------------------------------------------------------------

        private void onInvisibilityCommit(bool new_invis_state, int te)
        {
            if (mWearablePtr == null || !getIndex(out int index))
            {
                return;
            }
            if (new_invis_state)
            {
                LLLocalTextureObject lto = mWearablePtr.getLocalTextureObject(te);
                mPreviousAlphaTexture[te] = lto?.getID() ?? LLUUID.Null;
                LLAppearanceService.setTexture(mWearablePtr.getType(), index, te, IMG_INVISIBLE);
            }
            else
            {
                mPreviousAlphaTexture.TryGetValue(te, out LLUUID prev_id);
                if (prev_id.isNull() || prev_id == IMG_INVISIBLE)
                {
                    string s = OutfitAgentState.getString("UIImgDefaultAlphaUUID");
                    prev_id = string.IsNullOrEmpty(s) ? LLUUID.Parse("5748decc-f629-461c-9a36-a35a221fe21f") : LLUUID.Parse(s);
                }
                if (prev_id.isNull())
                {
                    return;
                }
                LLAppearanceService.setTexture(mWearablePtr.getType(), index, te, prev_id);
            }
            updatePanelPickerControls(mWearablePtr.getType());
        }

        private void updateAlphaCheckboxes()
        {
            if (mWearablePtr == null || !mPanels.TryGetValue(LLWearableType.EType.WT_ALPHA, out LLEditWearableSubpanel alpha))
            {
                return;
            }
            foreach ((string check, string tex) in AlphaChecks)
            {
                // !gAgentAvatarp->isTextureVisible(te, wearable): the wearable's local texture is IMG_INVISIBLE
                LLUUID id = mWearablePtr.getLocalTextureObject(teOf(tex))?.getID() ?? LLUUID.Null;
                alpha.setValue(check, id == IMG_INVISIBLE);
            }
        }

        private void initPreviousAlphaTextures()
        {
            if (mWearablePtr == null)
            {
                return;
            }
            foreach ((string _, string tex) in AlphaChecks)
            {
                int te = teOf(tex);
                LLLocalTextureObject lto = mWearablePtr.getLocalTextureObject(te);
                if (lto != null)
                {
                    mPreviousAlphaTexture[te] = lto.getID();
                }
            }
        }

        // ---- save / revert -----------------------------------------------------------------------------------------

        /// <summary>LLPanelEditWearable::saveChanges.</summary>
        public void saveChanges(bool force_save_as)
        {
            if (mWearablePtr == null || !isDirty())
            {
                return;
            }
            if (!getIndex(out int index))
            {
                OutfitService.LogWarning("wearable not found");
                return;
            }
            string new_name = mNameText;
            string description = "";
            LLViewerInventoryItem link_item = null;
            LLUUID cof = LLAppearanceMgr.instance().getCOF();
            foreach (LLViewerInventoryItem link in LLInventoryModel.gInventory.collectLinksTo(mWearablePtr.getItemID()))
            {
                if (link.getParentUUID() == cof)
                {
                    link_item = link;
                    break;
                }
            }
            if (link_item != null && link_item.getIsLinkType())
            {
                description = link_item.getActualDescription();
            }
            if (force_save_as)
            {
                LLAppearanceService.saveWearableAs(mWearablePtr.getType(), index, new_name, description);
                mNameText = mWearableItem?.getName() ?? "";
                setText("description", mNameText);
            }
            else
            {
                if (link_item != null)
                {
                    // link refresh: a new link to the item, the old link removed
                    LLViewerInventoryOps.link_inventory_array(cof, new List<LLInventoryObject> { link_item }, null);
                    LLViewerInventoryOps.remove_inventory_item(link_item.getUUID(), null);
                }
                LLAppearanceService.saveWearable(mWearablePtr.getType(), index, new_name);
            }
        }

        /// <summary>LLPanelEditWearable::revertChanges.</summary>
        public void revertChanges()
        {
            if (mWearablePtr == null || !isDirty() || !getIndex(out int index))
            {
                return;
            }
            LLAppearanceService.revertWearable(mWearablePtr.getType(), index);
            mNameText = mWearableItem?.getName() ?? "";
            setText("description", mNameText);
            updatePanelPickerControls(mWearablePtr.getType());
            updateTypeSpecificControls(mWearablePtr.getType());
            updateScrollingPanelUI();
        }
    }
}
