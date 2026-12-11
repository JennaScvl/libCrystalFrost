/*
 * libcrystalfrost - the texture / material picker (LLFloaterTexturePicker) as a renderer-built Frost Glass window.
 *
 * LLFloaterTexturePicker stays the logic: a real llui floater built from floater_texture_ctrl.xml by its own (ported)
 * class, opened by LLTextureCtrl::showPicker (a click on a texture or material swatch) as a dependent floater of the
 * control's floater, and closed by its OK / Cancel buttons, by the control or by its owner. Each control has its own
 * picker; the one opened last is mirrored. Once the renderer owns it ("own"), it draws muted and takes no mouse from
 * llui; its draw-time logic still runs.
 *
 * Not ported (CF-PORT-NEXT(LOCALTEXTURES)): the "Local" mode (files on disk): its radio item stays disabled.
 *
 * CHANNEL "texture_picker", library -> renderer:
 *   "open"   {}  a picker became visible (or another picker became the mirrored one: "open" again)
 *   "close"  {}  the mirrored picker was hidden or closed
 *   "state"  (only what changed since the last one)
 *     title      the floater's title ("Pick: Texture", "Pick: Material"...)
 *     widgets    {<xui name>: {...}}  port/cf_view_mirror.h (the inventory panel's own views are not in it)
 *     preview    what draw() draws in "preview_widget": {image_id (the asset; null id: none), material (the id is
 *                a material's), fallback (the image drawn without one), tentative, alpha}
 *     inventory  the "inventory panel" (LLAssetFilteredInventoryPanel) and its folder view: port/cf_folder_rows.h ROWS
 *
 * Renderer -> library ({"op":"model","channel":"texture_picker","action":...}):
 *   "own"        {owns: bool}
 *   "close"      {}  the window's close button: LLFloater::closeFloater
 *   "inv_mouse"  the pointer on the folder view: port/cf_folder_rows.h MOUSE
 *   "button" / "mouse" / "commit" / "edit" / "tab"  port/cf_view_mirror.h, by XUI name
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_TEXTUREPICKER_MODEL_H
#define CF_TEXTUREPICKER_MODEL_H

class LLFloater;

namespace cf
{
    namespace texture_picker
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the texture picker (it then draws muted and takes no mouse from llui).
        bool rendererOwns();

        // LLFloaterTexturePicker: a picker opened (it becomes the mirrored one) / is being destroyed.
        void shown(LLFloater* picker);
        void gone(LLFloater* picker);
    }
}

#endif // CF_TEXTUREPICKER_MODEL_H
