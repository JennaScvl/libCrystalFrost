/*
 * libcrystalfrost - the build floater (LLFloaterTools, floater_tools.xml) as a renderer-built Frost Glass window.
 *
 * Firestorm's build floater stays the logic: floater_tools.xml is built by llui with Firestorm's own classes
 * (port/llfloatertools.cpp, its panels port/llpanelpermissions.cpp (General), llpanelobject.cpp (Object),
 * llpanelvolume.cpp (Features), fspanelface.cpp (Texture: panel_fs_tools_texture.xml, inserted by
 * LLFloaterTools::postBuild), llpanelcontents.cpp (Content)), opened, refreshed and closed by Firestorm's own code
 * (LLToolMgr's build mode, the Build menu, the pie menu's Edit, LLSelectMgr's selection updates). Once the renderer
 * owns it ("own"), the floater draws muted and takes no mouse (LLFloaterTools: libcrystalfrost overrides); its
 * draw-time logic (LLFloaterTools::draw -> refresh) still runs. The renderer builds floater_tools.xml and
 * panel_fs_tools_texture.xml with the compartment's llui layout, inserts the Texture panel as postBuild does, draws
 * them and sends the user's input back.
 *
 * Widgets are published by XUI name with UNIQUE NAMES (port/cf_view_mirror.h: a repeated name is "<name>#2",
 * "<name>#3"... in llui's creation order; FSPanelFace's map tabs repeat theirs). Debugging aid: with CFBuildShowAllValues on, the panels
 * show the values of objects the agent may not modify (display only; see port/cf_settings.cpp).
 *
 * CHANNEL "build", library -> renderer:
 *   "open"   {}  the floater became visible (the renderer shows its window)
 *   "close"  {}  the floater was hidden or closed (Firestorm hides it while a tool drags, and closes it when build
 *               mode ends)
 *   "state"  (only what changed since the last one)
 *     title           the floater's title
 *     width, height   the floater's size (LLFloaterTools::onClickExpand and the tool modes change its height)
 *     widgets         {<xui name>: {...}}  port/cf_view_mirror.h; tab containers publish tabs_enabled (data), never
 *                     a current tab: the renderer owns which tab it shows
 *     contents        the Content tab's list ("contents_inventory", LLPanelObjectInventory): port/cf_folder_rows.h ROWS,
 *                     its status the text LLPanelObjectInventory::draw shows over an empty list ("Loading contents...")
 *     unported        {<xui name>: what}  sent with the first state: widgets whose targets are not ported (draw
 *                     red), and settings-bound controls whose setting nothing applies here (cf_prefs_unwired.h)
 *   "pick"   (only the keys Firestorm picked since the last one; neutral data, the renderer applies its own rule)
 *     focus           the panel the floater was opened for (LLFloaterTools::onOpen key: "Contents" from the
 *                     inventory tools, "Texture" from the face tool)
 *     material_type   "pbr" / "media" / "blinn_phong": FSPanelFace picked it (postBuild default)
 *     mat_channel     "diffuse" / "normal" / "specular": the Blinn-Phong map an edit or drop applied to (postBuild
 *                     default, texture commits, drags onto a swatch)
 *     pbr_channel     "all" / "base_color" / "normal" / "metallic" / "emissive" (postBuild default)
 *                     (the tab panel names are "panel_material_type_<type>", "panel_blinn_phong_<channel>",
 *                     "panel_pbr_transforms_<channel>")
 *
 * Renderer -> library ({"op":"model","channel":"build","action":...}):
 *   "own"    {build: bool}  the renderer draws the floater from now on; the library answers with the full state
 *   "close"  {}  the user closed the window: LLFloater::closeFloater (LLFloaterTools::onClose leaves build mode)
 *   "contents_mouse"  {event, x, y, mask}  the pointer on the Content tab's folder view (port/cf_folder_rows.h MOUSE);
 *            its right-click menu: "popup" / "popup_items" / "popup_close", "popup_click" (port/cf_popup_mirror.h)
 *   "info_panel_shown"  {panel}  the "Object Info Tabs" panel the window shows (send on "open" and whenever it
 *            changes): the library's record of it, which the Content list's layout and FSPanelFace's visibility hook
 *            (FSShowSelectedInBlinnPhong) depend on
 *   "material_type" {type} / "mat_channel" {channel} / "pbr_channel" {channel}  (tokens as in "pick") the
 *            texture panel's material type / map the window shows (send on "open" and whenever it changes): selects
 *            the library's tab record, running FSPanelFace's onMatTabChange / onMatChannelTabChange /
 *            onPBRChannelTabChange; the texture edits and drops read it (getCurrentMaterialType...)
 *   "button" / "mouse" / "commit" / "edit"  port/cf_view_mirror.h, by XUI name
 *
 * Drop targets (port/cf_dnd_model.h): {kind: "view", channel: "build", name, x, y}: "contents_inventory" the Content
 * tab's folder view (x, y in it), else the widget of that published name (x, y in the widget).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_BUILD_MODEL_H
#define CF_BUILD_MODEL_H

#include <string>

namespace cf
{
    namespace build
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the build floater (LLFloaterTools then draws muted and takes no mouse).
        bool rendererOwnsBuildFloater();

        // CF-DEVIATION: the renderer owns which tab its window shows. Firestorm's own tab picks (the tool that opened
        // the floater on a panel, FSPanelFace's material type / channel picks) are published as neutral "pick" data;
        // the renderer applies its own rule and tells the library what it shows ("info_panel_shown", "material_type",
        // "mat_channel", "pbr_channel").
        void noteOpenedOn(const std::string& panel);            // LLFloaterTools::onOpen(key)
        void noteMaterialType(const std::string& type);         // "pbr" / "media" / "blinn_phong"
        void noteMatChannel(const std::string& channel);        // "diffuse" / "normal" / "specular"
        void notePBRChannel(const std::string& channel);        // "all" / "base_color" / "normal" / "metallic" / "emissive"
    }
}

#endif // CF_BUILD_MODEL_H
