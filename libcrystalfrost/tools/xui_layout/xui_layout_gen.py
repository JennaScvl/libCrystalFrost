#!/usr/bin/env python3
"""
xui_layout_gen.py - writes Firestorm's XUI layouts as C# tables for the Frost Glass UI.

Part of libcrystalfrost (LGPL 2.1). The output goes to the C# compartment package
(libcrystalfrost/unity/Runtime/UI/Xui/Generated), which the Unity project references.

What it does, per XUI file, the way llui does it when it builds the file:
  * picks the file from the current skin, else from "default" (LLDir::findSkinnedFilenames, CURRENT_SKIN),
    and layers the language folder over the "en" one (LLXMLNode::getLayeredXMLNode / updateNode);
  * fills every widget's parameters from its widget template (widgets/<tag>.xml; LLUICtrlFactory's default
    params) under the node's own attributes;
  * follows panel "filename" references (LLPanel::initPanelXML);
  * resolves every widget's rectangle with LLView::applyXUILayout and ParamValue<LLRect>::updateValueFromBlock
    (topleft layout, *_pad / *_delta, negative coordinates, the default position below the last widget);
  * resolves "follows" (LLView::initFromParams).

Each widget's rect is the one llui creates it with: a "filename" panel's first children are built at the referenced
file's size (__ref_width / __ref_height / __ref_count) and the runtime replays the reshapes that follow, as llui does;
a floater root's rect is its final one, with __create_height the height before LLFloater::initFloaterXML's
header stretch.

The class-specific layout llui does at run time (layout stacks, tab containers, toolbars, scroll containers,
follows on resize) is the runtime's job (Runtime/UI/Layout), not this tool's.

Usage:
  python xui_layout_gen.py [--skin firestorm] [--lang en] [--out <dir>]
The files and templates to emit are listed in FILES / TEMPLATES below.
"""

import argparse
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = os.path.normpath(os.path.join(HERE, "..", ".."))                 # libcrystalfrost/libcrystalfrost
REPO = os.path.normpath(os.path.join(LIB, ".."))                        # the Firestorm fork
SKINS = os.path.join(REPO, "indra", "newview", "skins")
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import brand_skins  # noqa: E402
SOURCES = [os.path.join(REPO, "indra", "llui"), os.path.join(REPO, "indra", "newview"), os.path.join(LIB, "port")]
DEFAULT_OUT = os.path.join(LIB, "unity", "Runtime", "UI", "Xui", "Generated")

# The XUI files the Frost Glass UI builds from (add files here; the output has one C# file per XUI file).
FILES = [
    "panel_toolbar_view.xml",
    "panel_chiclet_bar.xml",
    "panel_stand_stop_flying.xml",
    "panel_button_checkbox.xml",
    "floater_toybox.xml",
    "menu_toolbars.xml",
    "menu_toolbars_horizontal.xml",
    "menu_toolbars_vertical.xml",
    "menu_fs_imchiclet_p2p.xml",
    "menu_fs_imchiclet_group.xml",
    "menu_fs_imchiclet_adhoc.xml",
    "menu_imchiclet_p2p.xml",
    "menu_imchiclet_group.xml",
    "menu_imchiclet_adhoc.xml",
    "menu_script_chiclet.xml",
    "menu_inv_offer_chiclet.xml",
    "menu_fs_im_well_button.xml",
    "menu_notification_well_button.xml",
    "floater_fs_group.xml",
    # the top strip (menu bar, status bar, navigation bar), its pop-ups and the teleport progress view
    "menu_viewer.xml",
    "panel_status_bar.xml",
    "panel_navigation_bar.xml",
    "favorites_bar_button.xml",     # the favorites bar's landmark buttons (LLFavoritesBarCtrl::getButtonParams)
    "panel_volume_pulldown.xml",
    "panel_presets_camera_pulldown.xml",
    "panel_presets_pulldown.xml",
    "panel_nearby_media.xml",
    "panel_progress.xml",
    "panel_progress_mini.xml",
    # the build floater (LLFloaterTools) and FSPanelFace's texture panel, which LLFloaterTools::postBuild builds in
    # code and inserts into its "Object Info Tabs" at PANEL_FACE
    "floater_tools.xml",
    "panel_fs_tools_texture.xml",
    # voice (FSFloaterVoiceControls, LLFloaterVoiceVolume)
    "floater_fs_voice_controls.xml",
    "floater_voice_volume.xml",
    "floater_about.xml",
    "floater_incoming_call.xml",
    "floater_outgoing_call.xml",
    # the colour picker (LLFloaterColorPicker)
    "floater_color_picker.xml",
    # the texture / material picker (LLFloaterTexturePicker)
    "floater_texture_ctrl.xml",
    # the inventory (LLFloaterSidePanelContainer "inventory": sidepanel_inventory.xml, panel_main_inventory.xml)
    "floater_my_inventory.xml",
    # the upload floaters (llviewermenufile.cpp's uploads: LLFloaterImagePreview, LLFloaterBvhPreview,
    # LLFloaterNameDesc's sound, anim and script previews)
    "floater_image_preview.xml",
    "floater_animation_bvh_preview.xml",
    "floater_animation_anim_preview.xml",
    "floater_sound_preview.xml",
    "floater_script_preview.xml",
    # the preferences (LLFloaterPreference and its tabs' panels) and the floaters they open: the proxy settings
    # (LLFloaterPreferenceProxy) and the key binding dialog (LLSetKeyBindDialog)
    "floater_preferences.xml",
    "floater_preferences_proxy.xml",
    "floater_select_key.xml",
    # the notecard and script previews (LLPreviewNotecard, LLPreviewLSL: floater_script_preview.xml above,
    # LLLiveLSLEditor) and the script panel LLScriptEdCore builds into them (panel_script_ed_preproc.xml while the
    # LSL preprocessor is on)
    "floater_preview_notecard.xml",
    "floater_live_lsleditor.xml",
    "panel_script_ed.xml",
    "panel_script_ed_preproc.xml",
    # the script editors' own floaters (port/cf_preview_model.h "tool_open"): LLFloaterSearchReplace,
    # LLFloaterGotoLine, LLFloaterScriptEdPrefs, LLFloaterScriptDebug (+ its output panel), LLFloaterScriptRecover
    "floater_search_replace.xml",
    "floater_goto_line.xml",
    "floater_script_ed_prefs.xml",
    "floater_script_debug.xml",
    "floater_script_debug_panel.xml",
    "floater_script_recover.xml",
    # parcel streamed music: the stream title floater and its history (FSFloaterStreamTitle, FSFloaterStreamTitleHistory;
    # Unity-written windows fed by CrystalFrost.Runtime.Audio.ParcelMusicState)
    "floater_fs_streamtitle.xml",
    "floater_fs_streamtitlehistory.xml",
    # LLPanelPrimMediaControls (unity/Runtime/Media/LLPanelPrimMediaControls.cs, Scripts/UI/Media/)
    "panel_prim_media_controls.xml",
    # LLFloaterMediaSettings and its panels (unity/Runtime/Media/LLFloaterMediaSettings.cs, Scripts/UI/Media/), and
    # LLFloaterWhiteListEntry (the Security panel's Add)
    "floater_media_settings.xml",
    "panel_media_settings_general.xml",
    "panel_media_settings_permissions.xml",
    "panel_media_settings_security.xml",
    "floater_whitelist_entry.xml",
    # the appearance floater (LLFloaterSidePanelContainer "appearance": floater_my_appearance.xml ->
    # sidepanel_appearance.xml, which pulls in the outfits, outfit editor and wearable editor panels and every
    # panel_edit_*.xml), and what its classes build in code: LLOutfitsList's accordion tabs, LLScrollingPanelParam
    # (+ Base), LLOutfitGalleryItem, the (unused by code, kept for completeness) list item panels, and the menus
    "floater_my_appearance.xml",
    # its panels on their own too (each is checked against llui alone: a hidden panel's views aren't in the floater's
    # dumps)
    "sidepanel_appearance.xml",
    "panel_outfits_inventory.xml",
    "panel_outfits_list.xml",
    "panel_outfit_gallery.xml",
    "panel_outfits_wearing.xml",
    "panel_outfit_edit.xml",
    "panel_cof_wearables.xml",
    "panel_edit_wearable.xml",
    "panel_edit_shape.xml",
    "panel_edit_skin.xml",
    "panel_edit_hair.xml",
    "panel_edit_eyes.xml",
    "panel_edit_shirt.xml",
    "panel_edit_pants.xml",
    "panel_edit_shoes.xml",
    "panel_edit_socks.xml",
    "panel_edit_jacket.xml",
    "panel_edit_skirt.xml",
    "panel_edit_gloves.xml",
    "panel_edit_undershirt.xml",
    "panel_edit_underpants.xml",
    "panel_edit_alpha.xml",
    "panel_edit_tattoo.xml",
    "panel_edit_universal.xml",
    "panel_edit_physics.xml",
    "outfit_accordion_tab.xml",
    "panel_scrolling_param.xml",
    "panel_scrolling_param_base.xml",
    "panel_outfit_gallery_item.xml",
    "panel_inventory_item.xml",
    "panel_clothing_list_item.xml",
    "panel_deletable_wearable_list_item.xml",
    "panel_dummy_clothing_list_item.xml",
    "panel_clothing_list_button_bar.xml",
    "panel_bodyparts_list_button_bar.xml",
    "menu_wearing_gear.xml",
    "menu_wearing_tab.xml",
    "menu_outfit_gear.xml",
    "menu_outfit_tab.xml",
    "menu_outfit_list_sort.xml",
    "menu_gallery_outfit_tab.xml",
    "menu_outfit_gallery_sort.xml",
    "menu_cof_gear.xml",
    "menu_cof_attachment.xml",
    "menu_cof_body_part.xml",
    "menu_cof_clothing.xml",
    "menu_wearable_list_item.xml",
    "menu_save_outfit.xml",
    "menu_add_wearable_gear.xml",
]

# Widget templates the runtime needs on their own (widgets created in code, e.g. toolbar buttons, chiclets).
TEMPLATES = [
    "button", "toolbar", "toolbar_vertical", "chiclet_panel", "chiclet_offer", "chiclet_script",
    "fs_chiclet_im_p2p", "fs_chiclet_im_group", "fs_chiclet_im_adhoc", "fs_nearby_chat_voice_monitor",
    "fs_nearby_chat_control", "chat_editor", "line_editor", "icon", "text", "panel", "layout_stack",
    "layout_panel", "floater", "check_box", "scroll_container", "scroll_list", "tab_container",
    "text_editor", "filter_editor", "combo_box", "spinner", "name_list", "texture_picker", "view_border",
    "flat_list_view", "group_drop_target", "scroll_column_header", "scroll_bar", "simple_text_editor", "search_editor",
    "menu_bar", "menu", "menu_item_call", "menu_item_check", "menu_item_separator", "menu_item_branch",
    "slider", "slider_bar", "progress_bar", "location_input", "favorites_bar", "search_combo_box", "pull_button",
    # the build floater's widgets (LLRadioGroup's items, LLMediaCtrl's LLWindowShade)
    "radio_group", "radio_item", "color_swatch", "flyout_button", "panel_inventory_object", "web_browser",
    "window_shade",
    # the texture picker's widgets (LLInventoryPanel's scroller)
    "inventory_panel", "scroll_container",
    # the inventory floater's widgets
    "recent_inventory_panel", "favorites_inventory_panel", "worn_inventory_panel", "single_folder_inventory_panel",
    "menu_button", "dnd_button",
    # the voice floaters' widgets
    "avatar_list", "avatar_icon", "output_monitor",
    # the script editors (LLScriptEditor, FSLSLPreProcViewer)
    "script_editor", "fs_lsl_preproc_viewer",
    # the appearance floater's widgets (LLAccordionCtrl, LLScrollingPanelList, LLWearableItemsList's items built
    # in code from their widget templates: llwearableitemslist.cpp, llinventoryitemslist.cpp)
    "accordion", "accordion_tab", "scrolling_panel_list", "labeled_back_button", "wearable_items_list",
    "inventory_list_item", "wearable_outfit_list_item", "clothing_list_item", "bodyparts_list_item",
    "deletable_wearable_list_item", "cof_wearable_list_item", "dummy_clothing_list_item",
]

# Param elements that hold several values (LLInitParam::Multiple): kept as child nodes, never flattened. Synonyms
# count: "combo_item" (LLComboBox::Params items), "radio_item" (LLRadioGroup::Params items).
MULTIPLE_PARAMS = {"string", "command", "item", "combo_item", "radio_item", "column", "row", "element", "columns", "rows", "tab", "entry",
                   "commit_callback", "init_callback", "enable_callback", "visibility_callback",
                   "on_check", "on_enable", "on_visible", "on_click", "on_commit", "validate_callback"}

FOLLOWS_NONE = 0x00
FOLLOWS_LEFT = 0x01
FOLLOWS_RIGHT = 0x02
FOLLOWS_TOP = 0x10
FOLLOWS_BOTTOM = 0x20
FOLLOWS_ALL = 0x33

VPAD = 4
MIN_WIDGET_HEIGHT = 10


# ---------------------------------------------------------------------------------------------------------------
# the widget registry: every tag llui (and our port) registers a widget creator for
# ---------------------------------------------------------------------------------------------------------------

REGISTER_RE = re.compile(r'Register<[^;()]*?>\s+[A-Za-z_][A-Za-z_0-9]*\s*\(\s*"([A-Za-z_0-9]+)"')


def widget_tags():
    tags = set()
    for root in SOURCES:
        if not os.path.isdir(root):
            continue
        for name in os.listdir(root):
            if not name.endswith(".cpp"):
                continue
            with open(os.path.join(root, name), encoding="utf-8", errors="replace") as f:
                for m in REGISTER_RE.finditer(f.read()):
                    tags.add(m.group(1).lower())
    return tags


# ---------------------------------------------------------------------------------------------------------------
# files (LLDir::findSkinnedFilenames + LLXMLNode::getLayeredXMLNode)
# ---------------------------------------------------------------------------------------------------------------

class Skin:
    def __init__(self, skin, lang):
        self.skin = skin
        self.lang = lang

    def paths(self, rel):
        """The layered files for rel (xui/<lang>/rel): the current skin's, else default's; "en" then the language."""
        out = []
        for lang in (["en"] if self.lang == "en" else ["en", self.lang]):
            for skin in [self.skin, "default"]:
                p = os.path.join(SKINS, skin, "xui", lang, rel)
                if os.path.isfile(p):
                    out.append(p)
                    break
        return out

    def load(self, rel):
        paths = self.paths(rel)
        if not paths:
            return None
        root = parse(paths[0])
        for layer in paths[1:]:
            update = parse(layer)
            if update.get("name", "") == root.get("name", ""):
                update_node(root, update)
        return root


def parse(path):
    # The XUI files are not always strict XML (stray text, entities); ElementTree copes with what llxml accepts
    # in practice. Comments are dropped.
    parser = ET.XMLParser(target=ET.TreeBuilder(insert_comments=False))
    with open(path, "rb") as f:
        data = f.read()
    # Brand the text as the deployed skin copies are (brand_skins.py), so the Frost Glass windows show what llui shows.
    text = data.decode("utf-8", errors="surrogateescape")
    if os.path.basename(path) == "menu_viewer.xml":
        text = brand_skins.edit_menus(text)
    data = brand_skins.transform(text).encode("utf-8", errors="surrogateescape")
    return ET.fromstring(data, parser=parser)


def update_node(node, update):
    """LLXMLNode::updateNode: values, existing attributes, then children matched by name (or value)."""
    if update.text is not None:
        node.text = update.text
    for k, v in update.attrib.items():
        if k in node.attrib:
            node.attrib[k] = v
    children = list(node)
    if not children:
        return
    i = 0
    last = 0
    for uc in update:
        if not children:
            break
        start = i
        while True:
            c = children[i]
            uname = uc.get("name", "")
            cname = c.get("name", "")
            if uname == "":
                uname = uc.get("value", "")
                cname = c.get("value", "")
            if cname != "" and uname == cname:
                update_node(c, uc)
                last = i
                i = (i + 1) % len(children)
                break
            i = (i + 1) % len(children)
            if i == last or i == start:
                break


# ---------------------------------------------------------------------------------------------------------------
# parameters
# ---------------------------------------------------------------------------------------------------------------

class Params:
    """A widget's flattened parameters: "a.b.c" -> value, plus the Multiple<> param children in order."""

    def __init__(self):
        self.attrs = {}
        self.multi = []     # ET elements

    def copy(self):
        p = Params()
        p.attrs = dict(self.attrs)
        p.multi = list(self.multi)
        return p


# Children that are parameters of the widget though their tag is also a widget's (the Params block declares a
# param of that name, so LLXUIParser reads them as params): (widget tag, child tag).
PARAM_CHILDREN = {
    ("toolbar", "button"), ("toolbar_vertical", "button"),
}


def text_contents(text):
    """LLXMLNode::getTextContents: quoted lines joined by newlines, else the text trimmed of spaces, tabs, newlines."""
    if not text:
        return ""
    ws = " \t\n"
    n = len(text) - len(text.lstrip(ws))
    if n < len(text) and text[n] == '"':
        lines = []
        rest = text[n:]
        while rest.startswith('"'):
            end = rest.find('"', 1)
            if end < 0:
                break
            lines.append(rest[1:end].replace("\\", ""))
            nxt = rest.find('"', end + 1)
            if nxt < 0:
                break
            rest = rest[nxt:]
        return "\n".join(lines)
    return text.strip(ws)


# LLTrans's default arguments (client/cf_ui.cpp init_default_trans_args, as llappviewer.cpp): each is strings.xml's
# string of that name, formatted with the ones set before it (std::set order); LLUIString formats every label, text
# and tool tip with them (llui's LLUIString::updateResult). The library leaves [VERSION] unformatted
# (SHORT_VIEWER_GENERATION: "V[VERSION]") and sets [CURRENT_GRID] at login (the generator leaves that one alone).
DEFAULT_TRANS_ARGS = ["SECOND_LIFE", "APP_NAME", "CAPITALIZED_APP_NAME", "CURRENT_GRID", "SECOND_LIFE_GRID",
                      "SUPPORT_SITE", "create_account_url", "DOWNLOAD_URL", "VIEWER_GENERATION",
                      "SHORT_VIEWER_GENERATION", "APP_NAME_ABBR"]
RUNTIME_ARGS = {"[CURRENT_GRID]", "[SECOND_LIFE]"}
_default_args = None


def default_args():
    global _default_args
    if _default_args is not None:
        return _default_args
    strings = {}
    for skin in ("default", "firestorm"):
        path = os.path.join(SKINS, skin, "xui", "en", "strings.xml")
        if not os.path.exists(path):
            continue
        for s in parse(path):
            if isinstance(s.tag, str) and s.tag == "string" and s.get("name"):
                strings[s.get("name")] = text_contents(s.text)
    args = {}
    for name in sorted(DEFAULT_TRANS_ARGS):
        if name in strings:
            args["[" + name + "]"] = format_args(strings[name], args)
    _default_args = {k: v for k, v in args.items() if k not in RUNTIME_ARGS}
    return _default_args


def format_args(text, args):
    """LLStringUtil::format: each [KEY] that args has is replaced (one pass, left to right)."""
    if "[" not in text:
        return text
    return re.sub(r"\[[A-Za-z0-9_]+\]", lambda m: args.get(m.group(0), m.group(0)), text)


# The parameters LLUIString holds (a label, a text, a tool tip, a title): formatted with the default arguments.
DISPLAY_PARAMS = {"label", "label_selected", "label_unselected", "tool_tip", "value", "initial_value", "title",
                  "short_title"}


def flatten(element, tag, widget_set, prefix, params, widget_children, template=False):
    """Reads an element's attributes and param children into params; widget children go to widget_children.
    In a widget template (template=True) every child is a param (templates carry no child widgets). A widget's
    text contents are its "value" parameter (LLXUIParser::readXUIImpl). Labels, texts and tool tips are formatted
    with LLTrans's default arguments (DISPLAY_PARAMS)."""
    for k, v in element.attrib.items():
        if prefix == "" and k in DISPLAY_PARAMS:
            v = format_args(v, default_args())
        params.attrs[prefix + k] = v
    if prefix == "" and not template:
        contents = text_contents(element.text)
        if contents:
            params.attrs["value"] = format_args(contents, default_args())
    for child in element:
        if not isinstance(child.tag, str):
            continue
        ctag = child.tag
        # "<button.commit_callback>" inside <button>: a param of the parent
        if "." in ctag and ctag.split(".")[0].lower() == tag.lower():
            ctag = ctag.split(".", 1)[1]
            is_widget = False
        else:
            is_widget = (prefix == "" and not template and ctag.lower() in widget_set
                         and (tag.lower(), ctag.lower()) not in PARAM_CHILDREN)
        if is_widget:
            widget_children.append(child)
        elif ctag in MULTIPLE_PARAMS or ctag.split(".")[-1] in MULTIPLE_PARAMS:
            if prefix == "":
                params.multi.append(child)
        else:
            if child.text and child.text.strip():
                params.attrs[prefix + ctag] = child.text.strip()
            flatten(child, ctag, widget_set, prefix + ctag + ".", params, widget_children, template)


# The registered param block each widget's Params derives from (LLInitParam::Block<Params, Base::Params>), by tag:
# LLUICtrlFactory::ParamDefaults fills a widget's defaults from its own template first, then from its base blocks'
# templates (most specific first). Blocks with no tag (LLF32UICtrl, ...) are skipped; "ui_ctrl" and
# "view" have no values.
TEMPLATE_BASE = {
    "text_editor": "simple_text_editor",    # LLViewerTextEditor -> LLTextEditor
    "chat_editor": "simple_text_editor",    # LLChatEntry -> LLTextEditor
    "simple_text_editor": "textbase",       # LLTextEditor -> LLTextBase ("textbase": lltextbase.cpp registers it)
    "text": "textbase",                     # LLTextBox -> LLTextBase
    "filter_editor": "search_editor",       # LLFilterEditor -> LLSearchEditor
    "search_editor": "line_editor",         # LLSearchEditor -> LLLineEditor
    "fs_copytrans_inventory_drop_target": "line_editor",   # FSCopyTransInventoryDropTarget -> LLLineEditor
    "fs_embedded_item_drop_target": "text",                # FSEmbeddedItemDropTarget -> LLTextBox
    "name_list": "fs_scroll_list",          # LLNameListCtrl -> FSScrollListCtrl
    "fs_scroll_list": "scroll_list",        # FSScrollListCtrl -> LLScrollListCtrl
    "scroll_column_header": "button",       # LLScrollColumnHeader -> LLButton
    "flat_list_view": "scroll_container",   # LLFlatListView -> LLScrollContainer
    "avatar_list": "flat_list_view",        # LLAvatarList -> LLFlatListViewEx (no tag) -> LLFlatListView
    "avatar_icon": "icon",                  # LLAvatarIconCtrl -> LLIconCtrl
    "group_icon": "icon",                   # LLGroupIconCtrl -> LLIconCtrl
    "tab_container": "panel",               # LLTabContainer -> LLPanel
    "layout_panel": "panel",                # LLLayoutPanel -> LLPanel
    "floater": "panel",                     # LLFloater -> LLPanel
    "multi_floater": "floater",             # LLMultiFloater -> LLFloater (LLFloaterScriptDebug's floater_script_debug.xml)
    "location_input": "combo_box",          # LLLocationInputCtrl -> LLComboBox
    "search_combo_box": "combo_box",        # LLSearchComboBox -> LLComboBox
    "pull_button": "button",                # LLPullButton -> LLButton
    "flyout_button": "combo_box",           # LLFlyoutButton -> LLComboBox
    "radio_item": "check_box",              # LLRadioGroup::ItemParams -> LLCheckBoxCtrl ("radio_item": the
                                            # LLWidgetNameRegistry name llradiogroup.cpp gives ItemParams)
    "panel_inventory_object": "panel",      # LLPanelObjectInventory -> LLPanel
    "web_browser": "panel",                 # LLMediaCtrl -> LLPanel
    "inventory_panel": "panel",             # LLInventoryPanel -> LLPanel
    "asset_filtered_inv_panel": "inventory_panel",  # LLAssetFilteredInventoryPanel -> LLInventoryPanel
    "recent_inventory_panel": "inventory_panel",    # LLInventoryRecentItemsPanel -> LLInventoryPanel
    "favorites_inventory_panel": "inventory_panel", # LLInventoryFavoritesItemsPanel -> LLInventoryPanel
    "worn_inventory_panel": "inventory_panel",      # LLInventoryWornItemsPanel -> LLInventoryPanel
    "single_folder_inventory_panel": "inventory_panel",  # LLInventorySingleFolderPanel -> LLInventoryPanel
    "menu_button": "button",                # LLMenuButton -> LLButton
    "dnd_button": "button",                 # LLDragAndDropButton -> LLButton
    # the appearance floater's widgets
    "accordion": "panel",                   # LLAccordionCtrl -> LLPanel
    "labeled_back_button": "button",        # LLLabledBackButton -> LLButton (llpaneleditwearable.cpp)
    "wearable_items_list": "flat_list_view",    # LLWearableItemsList -> LLInventoryItemsList -> LLFlatListViewEx
                                                # (no tags) -> LLFlatListView
    "inventory_list_item": "panel",         # LLPanelInventoryListItemBase -> LLPanel
    "wearable_outfit_list_item": "inventory_list_item",     # LLPanelWearableOutfitItem -> LLPanelWearableListItem
                                                            # (no tag) -> LLPanelInventoryListItemBase
    "deletable_wearable_list_item": "inventory_list_item",  # LLPanelDeletableWearableListItem -> ...
    "clothing_list_item": "deletable_wearable_list_item",   # LLPanelClothingListItem -> LLPanelDeletableWearableListItem
    "bodyparts_list_item": "inventory_list_item",           # LLPanelBodyPartsListItem -> LLPanelWearableListItem
    "cof_wearable_list_item": "wearable_outfit_list_item",  # FSPanelCOFWearableOutfitListItem -> LLPanelWearableOutfitItem
    "dummy_clothing_list_item": "inventory_list_item",      # LLPanelDummyClothingListItem -> LLPanelWearableListItem
}


class Templates:
    def __init__(self, skin, widget_set):
        self.skin = skin
        self.widget_set = widget_set
        self.cache = {}

    def own(self, tag):
        """LLUICtrlFactory::loadWidgetTemplate: widgets/<tag>.xml (layered); empty when there is none."""
        params = Params()
        root = self.skin.load(os.path.join("widgets", tag + ".xml"))
        if root is not None:
            flatten(root, tag, self.widget_set, "", params, [], template=True)
        return params

    def get(self, tag):
        """ParamDefaults<T::Params>: the tag's template, then its base blocks' templates under it."""
        tag = tag.lower()
        if tag not in self.cache:
            params = self.own(tag)
            base = TEMPLATE_BASE.get(tag)
            while base:
                b = self.own(base)
                for k, v in b.attrs.items():
                    params.attrs.setdefault(k, v)
                params.multi = params.multi + list(b.multi)
                base = TEMPLATE_BASE.get(base)
            self.cache[tag] = params
        return self.cache[tag]


# ---------------------------------------------------------------------------------------------------------------
# rectangles
# ---------------------------------------------------------------------------------------------------------------

class Rect:
    def __init__(self, left=0, top=0, right=0, bottom=0):
        self.left, self.top, self.right, self.bottom = left, top, right, bottom

    @property
    def width(self):
        return self.right - self.left

    @property
    def height(self):
        return self.top - self.bottom

    def translate(self, dx, dy):
        self.left += dx
        self.right += dx
        self.top += dy
        self.bottom += dy

    def copy(self):
        return Rect(self.left, self.top, self.right, self.bottom)

    def is_empty(self):
        return self.left == self.right or self.bottom == self.top


class P:
    """An LLInitParam value with its provided flag."""

    def __init__(self, value=0, provided=False):
        self.value = value
        self.provided = provided

    def set(self, value, provided):
        self.value = value
        self.provided = provided


def to_int(s):
    try:
        return int(float(s))
    except (TypeError, ValueError):
        return 0


def apply_xui_layout(attrs, parent_rect, parent_layout, last_child_rect):
    """LLView::applyXUILayout + ParamValue<LLRect>::updateValueFromBlock. Returns (rect, layout)."""
    rp = {k: (P(to_int(attrs[k]), True) if k in attrs else P()) for k in
          ("left", "right", "top", "bottom", "width", "height", "bottom_delta", "top_pad", "top_delta",
           "left_delta", "left_pad")}
    layout = attrs.get("layout", "")
    if layout == "":
        layout = parent_layout
    layout_rect = parent_rect.copy()
    default_rect = parent_rect.copy()
    topleft = layout == "topleft"

    left, right, top, bottom, width, height = rp["left"], rp["right"], rp["top"], rp["bottom"], rp["width"], rp["height"]
    if left.provided:
        left.value = left.value + (layout_rect.left if left.value >= 0 else layout_rect.right)
    if right.provided:
        right.value = right.value + (layout_rect.left if right.value >= 0 else layout_rect.right)
    if bottom.provided:
        bottom.value = bottom.value + (layout_rect.bottom if bottom.value >= 0 else layout_rect.top)
        if topleft:
            bottom.value = layout_rect.bottom + layout_rect.top - bottom.value
    if top.provided:
        top.value = top.value + (layout_rect.bottom if top.value >= 0 else layout_rect.top)
        if topleft:
            top.value = layout_rect.bottom + layout_rect.top - top.value

    # DEPRECATE: automatically fall back to height of MIN_WIDGET_HEIGHT pixels
    if not height.provided and not top.provided and height.value == 0:
        height.set(MIN_WIDGET_HEIGHT, True)

    default_rect.translate(0, default_rect.height)
    if last_child_rect is not None:
        default_rect = last_child_rect.copy()

    bottom_delta, top_pad, top_delta = rp["bottom_delta"], rp["top_pad"], rp["top_delta"]
    left_delta, left_pad = rp["left_delta"], rp["left_pad"]
    if topleft:
        if bottom_delta.provided:
            bottom_delta.value = -bottom_delta.value
        elif top_pad.provided:
            bottom_delta.set(-(height.value + top_pad.value), True)
        elif top_delta.provided:
            bottom_delta.set(-(top_delta.value + height.value - default_rect.height), True)
        elif not left_delta.provided and not left_pad.provided:
            bottom_delta.set(-(height.value + VPAD), False)
        else:
            bottom_delta.set(0, False)
        if not left_delta.provided:
            left_delta.set(0, False)
        if left_pad.provided:
            left_delta.set(left_pad.value + default_rect.width, False)
        default_rect.translate(left_delta.value, bottom_delta.value)
    else:
        if not bottom_delta.provided:
            bottom_delta.set(-(height.value + VPAD), False)
        if not left_delta.provided:
            left_delta.set(0, False)
        default_rect.translate(left_delta.value, bottom_delta.value)

    # this handles case where *both* x and x_delta are provided
    if bottom_delta.provided:
        bottom.set(0, False)
    if left_delta.provided:
        left.set(0, False)

    if not left.provided:
        left.set(default_rect.left, False)
    if not bottom.provided:
        bottom.set(default_rect.bottom, False)
    if not top.provided:
        top.set(default_rect.top, False)
    if not right.provided:
        right.set(default_rect.right, False)
    if not width.provided:
        width.set(default_rect.width, False)
    if not height.provided:
        height.set(default_rect.height, False)

    # ParamValue<LLRect>::updateValueFromBlock
    r = Rect()
    if left.provided and right.provided:
        r.left, r.right = left.value, right.value
    elif width.provided:
        if right.provided:
            r.right = right.value
            r.left = right.value - width.value
        else:
            r.left = left.value
            r.right = left.value + width.value
    else:
        r.left, r.right = left.value, right.value
    if bottom.provided and top.provided:
        r.bottom, r.top = bottom.value, top.value
    elif height.provided:
        if top.provided:
            r.top = top.value
            r.bottom = top.value - height.value
        else:
            r.bottom = bottom.value
            r.top = bottom.value + height.value
    else:
        r.bottom, r.top = bottom.value, top.value
    return r, layout


def saved_layout_sizes():
    """The defaults of the "layout_size_<stack>" account settings (LLLayoutStack's <FS:Zi> save_sizes)."""
    path = os.path.join(REPO, "indra", "newview", "app_settings", "settings_per_account.xml")
    out = {}
    if not os.path.isfile(path):
        return out
    root = ET.parse(path).getroot()
    top = root.find("map")
    if top is None:
        return out
    items = list(top)
    for i in range(0, len(items) - 1, 2):
        key, value = items[i], items[i + 1]
        if key.tag != "key" or not (key.text or "").startswith("layout_size_"):
            continue
        entries = list(value)
        for j in range(0, len(entries) - 1, 2):
            if entries[j].tag == "key" and entries[j].text == "Value":
                arr = entries[j + 1]
                out[key.text] = [to_int(e.text) for e in arr] if arr.tag == "array" else []
    return out


# Classes whose initFromParams overrides the follows flags: LLLayoutPanel::initFromParams -> setFollowsNone()
FOLLOWS_OVERRIDE = {"layout_panel": FOLLOWS_NONE}


def parse_follows(attrs):
    """LLView::parseFollowsFlags: the follows string's tokens, else the flags; none when not provided (the XUI's
    or its widget template's): LLView's constructor starts from FOLLOWS_NONE and keeps it."""
    s = attrs.get("follows", None)
    if s is None:
        s = attrs.get("follows.string", None)
    if s is None:
        flags = attrs.get("follows.flags", None)
        return to_int(flags) if flags is not None else FOLLOWS_NONE
    flags = 0
    for token in re.split(r"[|,\s]+", s.strip()):
        flags |= {"left": FOLLOWS_LEFT, "right": FOLLOWS_RIGHT, "top": FOLLOWS_TOP, "bottom": FOLLOWS_BOTTOM,
                  "all": FOLLOWS_ALL}.get(token, 0)
    return flags


# ---------------------------------------------------------------------------------------------------------------
# the tree
# ---------------------------------------------------------------------------------------------------------------

class Node:
    def __init__(self, tag, params):
        self.tag = tag
        self.params = params
        self.name = params.attrs.get("name", tag)
        self.rect = Rect()
        self.create_rect = None    # the rect llui creates the widget with (before its parents' reshapes); None: rect
        self.ref_size = None       # a "filename" panel: the referenced file's size its first children are built at
        self.ref_count = 0         # ... and how many of the children come from that file
        self.create_height = None  # a floater root: its height before the header stretch
        self.layout = ""
        self.follows = FOLLOWS_LEFT | FOLLOWS_TOP
        self.widgets = []
        self.multi = []     # (tag, attrs, text)

    def reshape(self, width, height):
        """LLView::reshape: the children follow."""
        dw = width - self.rect.width
        dh = height - self.rect.height
        if dw == 0 and dh == 0:
            return
        self.rect.right = self.rect.left + width
        self.rect.top = self.rect.bottom + height
        for c in self.widgets:
            cr = c.rect.copy()
            fl, fr = c.follows & FOLLOWS_LEFT, c.follows & FOLLOWS_RIGHT
            ft, fb = c.follows & FOLLOWS_TOP, c.follows & FOLLOWS_BOTTOM
            if fr and fl:
                cr.right += dw
            elif fr:
                cr.left += dw
                cr.right += dw
            if ft and fb:
                cr.top += dh
            elif ft:
                cr.top += dh
                cr.bottom += dh
            dx = cr.left - c.rect.left
            dy = cr.bottom - c.rect.bottom
            c.rect.translate(dx, dy)
            if cr.width != c.rect.width or cr.height != c.rect.height:
                c.reshape(cr.width, cr.height)


class Builder:
    def __init__(self, skin, widget_set):
        self.skin = skin
        self.widget_set = widget_set
        self.templates = Templates(skin, widget_set)
        self.saved_sizes = saved_layout_sizes()
        self.warnings = []

    def own_params(self, element, tag):
        own = Params()
        widget_children = []
        flatten(element, tag, self.widget_set, "", own, widget_children)
        return own, widget_children

    def params_for(self, element, tag, *layers):
        """getDefaultParams<T> (the template), then LLXUIParser::readXUI of each layer, then of the element."""
        params = self.templates.get(tag).copy()
        widget_children = []
        for el in list(layers) + [element]:
            own, kids = self.own_params(el, tag)
            params.attrs.update(own.attrs)
            params.multi = params.multi + own.multi
            widget_children = kids     # the last layer's (the caller builds the referenced file's separately)
        return params, widget_children

    def build_root(self, rel):
        root = self.skin.load(rel)
        if root is None:
            raise SystemExit("not found: " + rel)
        tag = root.tag.lower()
        params, children = self.params_for(root, tag)
        node = Node(tag, params)
        node.layout = params.attrs.get("layout", "")
        if tag in ("floater", "multi_floater") and node.layout == "":
            # A floater whose XUI and template (the firestorm skin's widgets/floater.xml has no layout) give none lays
            # its children out "topleft" in llui all the same (observed: xui_check floater_script_recover.xml, whose
            # buttons give no layout and sit where topleft puts them; the source of that default is not traced yet).
            node.layout = "topleft"
            params.attrs["layout"] = "topleft"     # the C# runtime lays the children out from the root's attrs
        w = to_int(params.attrs.get("width", 0))
        h = to_int(params.attrs.get("height", 0))
        node.rect = Rect(0, h, w, 0)
        node.follows = parse_follows(params.attrs)
        self.add_multi(node, params)
        self.build_children(node, children)
        if tag in ("floater", "multi_floater"):
            # LLFloater::initFloaterXML: "stretch the floater vertically, don't move widgets" by
            # header_height - legacy_header_height (the widgets keep their place from the bottom). The emitted rect
            # is the stretched one; the C# LLFloater builds at __create_height and stretches as llui does.
            stretch = to_int(params.attrs.get("header_height", 0)) - to_int(params.attrs.get("legacy_header_height", 0))
            if stretch > 0:
                node.create_height = node.rect.height
                node.rect.top += stretch
        return node

    def add_multi(self, node, params):
        for m in params.multi:
            node.multi.append((m.tag, dict(m.attrib), (m.text or "").strip(), list(m)))

    def restore_saved_size(self, stack, panel):
        """LLLayoutStack::addChild (<FS:Zi> save_sizes): with saved sizes, the panel takes mSavedSizes[getChildCount()]
        along the stack's orientation before its children are built. getChildCount() counts the resize bars too, so
        the n-th panel reads index 2n (undefined -> 0)."""
        if stack.tag != "layout_stack" or panel.tag != "layout_panel":
            return
        if stack.params.attrs.get("save_sizes", "false") not in ("true", "1"):
            return
        saved = self.saved_sizes.get("layout_size_" + stack.name.replace(" ", "_"), [])
        if not saved:
            return
        index = 2 * len(stack.widgets)
        dim = saved[index] if index < len(saved) else 0
        if stack.params.attrs.get("orientation", "") == "horizontal":
            panel.rect.right = panel.rect.left + dim
        else:
            panel.rect.top = panel.rect.bottom + dim

    def build_children(self, parent, elements):
        for el in elements:
            child = self.build_widget(el, parent)
            if child is not None:
                parent.widgets.append(child)

    def build_widget(self, element, parent):
        tag = element.tag.lower()
        params, children = self.params_for(element, tag)
        filename = params.attrs.get("filename", "")
        referenced_children = []
        referenced_size = None
        if filename:
            # LLPanel::initPanelXML: the referenced file's root params, then the node's; its children are built at
            # the referenced size, then the panel takes its final rect (the children follow)
            ref = self.skin.load(filename)
            if ref is None:
                self.warnings.append("missing referenced file " + filename)
            else:
                ref_params, referenced_children = self.params_for(ref, tag)
                params, children = self.params_for(element, tag, ref)
                referenced_size = (to_int(ref_params.attrs.get("width", 0)), to_int(ref_params.attrs.get("height", 0)))
        node = Node(tag, params)
        last = parent.widgets[-1].rect if parent.widgets else None
        node.rect, node.layout = apply_xui_layout(params.attrs, Rect(0, parent.rect.height, parent.rect.width, 0),
                                                  parent.layout, last)
        node.follows = FOLLOWS_OVERRIDE.get(tag, parse_follows(params.attrs))
        self.add_multi(node, params)
        self.restore_saved_size(parent, node)
        node.create_rect = node.rect.copy()
        if referenced_children:
            final = node.rect.copy()
            node.rect = Rect(final.left, final.bottom + referenced_size[1], final.left + referenced_size[0], final.bottom)
            node.ref_size = referenced_size
            self.build_children(node, referenced_children)
            node.ref_count = len(node.widgets)
            node.reshape(final.width, final.height)
            node.rect = final
        self.build_children(node, children)
        return node


# ---------------------------------------------------------------------------------------------------------------
# C#
# ---------------------------------------------------------------------------------------------------------------

def cs_string(s):
    s = s.replace("\\", "\\\\").replace("\"", "\\\"").replace("\r", "\\r").replace("\n", "\\n").replace("\t", "\\t")
    return "\"" + s + "\""


def cs_ident(rel):
    base = os.path.splitext(os.path.basename(rel))[0]
    return "".join(p[:1].upper() + p[1:] for p in re.split(r"[^A-Za-z0-9]+", base) if p)


def emit_multi(m, indent):
    tag, attrs, text, children = m
    pairs = ", ".join(cs_string(k) + ", " + cs_string(v) for k, v in attrs.items())
    kids = ""
    if children:
        kids = ", new[]\n" + indent + "{\n" + ",\n".join(
            emit_multi((c.tag, dict(c.attrib), (c.text or "").strip(), list(c)), indent + "    ") for c in children) + \
               "\n" + indent + "}"
    return indent + "    P(" + cs_string(tag) + ", " + cs_string(text) + ", new string[] { " + pairs + " }" + kids + ")"


def emit_node(node, indent):
    pairs = []
    for k in sorted(node.params.attrs.keys()):
        pairs.append(cs_string(k) + ", " + cs_string(node.params.attrs[k]))
    if node.ref_size is not None:
        # XuiNode.RefWidth / RefHeight / RefCount: the runtime builds a "filename" panel as LLPanel::initPanelXML does
        pairs += [cs_string("__ref_width") + ", " + cs_string(str(node.ref_size[0])),
                  cs_string("__ref_height") + ", " + cs_string(str(node.ref_size[1])),
                  cs_string("__ref_count") + ", " + cs_string(str(node.ref_count))]
    if node.create_height is not None:
        pairs.append(cs_string("__create_height") + ", " + cs_string(str(node.create_height)))
    # the rect the widget is created with: the runtime replays the reshapes llui makes after that
    r = node.create_rect if node.create_rect is not None else node.rect
    s = indent + "W(" + cs_string(node.tag) + ", " + cs_string(node.name) + ", " + \
        "%d, %d, %d, %d, 0x%02X" % (r.left, r.bottom, r.width, r.height, node.follows)
    s += ",\n" + indent + "  new string[] { " + ", ".join(pairs) + " }"
    if node.multi:
        s += ",\n" + indent + "  new XuiParam[]\n" + indent + "  {\n" + ",\n".join(
            emit_multi(m, indent + "  ") for m in node.multi) + "\n" + indent + "  }"
    else:
        s += ", null"
    if node.widgets:
        s += ",\n" + indent + "  new XuiNode[]\n" + indent + "  {\n" + ",\n".join(
            emit_node(c, indent + "    ") for c in node.widgets) + "\n" + indent + "  }"
    else:
        s += ", null"
    return s + ")"


HEADER = """// <auto-generated>
// Generated by libcrystalfrost/tools/xui_layout/xui_layout_gen.py from Firestorm's XUI ({source}, skin "{skin}",
// language "{lang}"). Do not edit; run the tool again.
// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// </auto-generated>
"""


def write_file(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def compare(node, dump, path, out):
    """Checks the generated rects against llui's (cftest {"op":"xui_dump"}): the from-XUI children in order."""
    if dump is None:
        out.append(path + ": no llui view")
        return
    r = dump.get("r", [0, 0, 0, 0])
    mine = [node.rect.left, node.rect.bottom, node.rect.width, node.rect.height]
    if path.count("/") == 0:
        mine[0], mine[1] = r[0], r[1]      # the root's position is the caller's
    if mine != r:
        out.append("%s (%s): generated %s, llui %s" % (path, node.tag, mine, r))
    if node.follows != dump.get("f", node.follows):
        out.append("%s (%s): follows generated 0x%02X, llui 0x%02X" % (path, node.tag, node.follows, dump.get("f")))
    xui = [c for c in dump.get("c", []) if c.get("x")]
    for i, child in enumerate(node.widgets):
        d = xui[i] if i < len(xui) else None
        if d is not None and d.get("n") != child.name:
            out.append("%s/%s: llui has %s here" % (path, child.name, d.get("n")))
        compare(child, d, path + "/" + child.name, out)
    if len(xui) > len(node.widgets):
        out.append("%s: llui has %d more from-XUI children: %s" % (path, len(xui) - len(node.widgets),
                                                                  [c.get("n") for c in xui[len(node.widgets):]]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", default="", help="a folder of llui dumps (<file>.json from cftest xui_dump) to compare")
    ap.add_argument("--skin", default="firestorm")
    ap.add_argument("--lang", default="en")
    ap.add_argument("--out", default=DEFAULT_OUT)
    args = ap.parse_args()

    skin = Skin(args.skin, args.lang)
    widget_set = widget_tags()
    builder = Builder(skin, widget_set)

    if args.check:
        import json
        failures = 0
        for rel in FILES:
            dump_path = os.path.join(args.check, rel + ".json")
            if not os.path.isfile(dump_path):
                continue
            with open(dump_path, encoding="utf-8") as f:
                dump = json.load(f)
            diffs = []
            compare(builder.build_root(rel), dump, builder.build_root(rel).name, diffs)
            print("%s: %s" % (rel, "matches llui" if not diffs else "%d differences" % len(diffs)))
            for d in diffs:
                print("    " + d)
            failures += len(diffs)
        sys.exit(1 if failures else 0)

    entries = []
    for rel in FILES:
        node = builder.build_root(rel)
        ident = cs_ident(rel)
        text = HEADER.format(source=rel, skin=args.skin, lang=args.lang)
        text += "using static CrystalFrost.Runtime.UI.Xui.XuiNode;\n\n"
        text += "namespace CrystalFrost.Runtime.UI.Xui\n{\n    public static partial class XuiFiles\n    {\n"
        text += "        private static XuiNode Build" + ident + "()\n        {\n            return\n"
        text += emit_node(node, "            ") + ";\n        }\n    }\n}\n"
        write_file(os.path.join(args.out, ident + ".g.cs"), text)
        entries.append((rel, ident))

    # templates
    t = HEADER.format(source="widgets/*.xml", skin=args.skin, lang=args.lang)
    t += "using static CrystalFrost.Runtime.UI.Xui.XuiNode;\n\n"
    t += "namespace CrystalFrost.Runtime.UI.Xui\n{\n    public static partial class XuiFiles\n    {\n"
    t += "        private static void AddTemplates(System.Collections.Generic.Dictionary<string, System.Func<XuiNode>> map)\n"
    t += "        {\n"
    for tag in TEMPLATES:
        params = builder.templates.get(tag)
        node = Node(tag, params)
        node.name = tag
        node.follows = parse_follows(params.attrs)
        builder.add_multi(node, params)
        t += "            map[" + cs_string(tag) + "] = () =>\n" + emit_node(node, "                ") + ";\n"
    t += "        }\n\n"
    t += "        private static void AddFiles(System.Collections.Generic.Dictionary<string, System.Func<XuiNode>> map)\n"
    t += "        {\n"
    for rel, ident in entries:
        t += "            map[" + cs_string(rel) + "] = Build" + ident + ";\n"
    t += "        }\n    }\n}\n"
    write_file(os.path.join(args.out, "Templates.g.cs"), t)

    # the skin's image names (textures.xml: "default", then the skin's entries over them, as LLUIImageList loads)
    textures = {}
    for skin_dir in ["default", args.skin]:
        path = os.path.join(SKINS, skin_dir, "textures", "textures.xml")
        if not os.path.isfile(path):
            continue
        for t in parse(path):
            if not isinstance(t.tag, str) or t.tag != "texture" or "name" not in t.attrib:
                continue
            a = t.attrib
            textures[a["name"]] = (a.get("file_name", ""), to_int(a.get("scale.left", 0)), to_int(a.get("scale.top", 0)),
                                   to_int(a.get("scale.right", 0)), to_int(a.get("scale.bottom", 0)))
    t = HEADER.format(source="textures/textures.xml", skin=args.skin, lang=args.lang)
    t += "namespace CrystalFrost.Runtime.UI.Xui\n{\n    public static partial class XuiSkin\n    {\n"
    t += "        private static void AddTextures(System.Collections.Generic.Dictionary<string, SkinTexture> map)\n        {\n"
    for name in sorted(textures):
        f, l, tp, r, b = textures[name]
        t += "            map[%s] = new SkinTexture(%s, %d, %d, %d, %d);\n" % (cs_string(name), cs_string(f), l, tp, r, b)
    t += "        }\n    }\n}\n"
    write_file(os.path.join(args.out, "SkinTextures.g.cs"), t)

    for w in builder.warnings:
        print("warning: " + w, file=sys.stderr)
    print("wrote %d files and %d templates to %s" % (len(entries), len(TEMPLATES), args.out))


if __name__ == "__main__":
    main()
