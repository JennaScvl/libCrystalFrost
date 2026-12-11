/*
 * libcrystalfrost - the colour picker (LLFloaterColorPicker) as a renderer-built Frost Glass window.
 *
 * LLFloaterColorPicker stays the logic: a real llui floater built from floater_color_picker.xml by its own (ported)
 * class, opened by LLColorSwatchCtrl::showPicker (a click on a colour swatch) as a dependent floater of the swatch's
 * floater, and closed by its OK / Cancel buttons, by the swatch (disabled, destroyed) or by its owner. Each swatch has
 * its own picker; the one shown last is mirrored. Once the renderer owns it ("own"), it draws muted and takes no
 * mouse from llui; its draw-time logic still runs.
 *
 * CHANNEL "color_picker", library -> renderer:
 *   "open"   {}  a picker became visible (or another picker became the mirrored one: "open" again)
 *   "close"  {}  the mirrored picker was hidden or closed
 *   "state"  (only what changed since the last one)
 *     title    the floater's title
 *     widgets  {<xui name>: {...}}  port/cf_view_mirror.h
 *     picker   LLFloaterColorPicker::draw's own drawing, in the floater's llui coordinates (origin bottom left):
 *       rgb      {left, top, width, height}  the hue / saturation image (hslToRgb(x, y, 0.5))
 *       lum      {left, top, width, height, marker}  the luminance slider (hslToRgb(h, s, y)) and its marker size
 *       swatch   {left, top, width, height}  the current colour
 *       palette  {left, top, width, height, columns, rows, colors: ["#RRGGBBAA" x columns * rows], highlight}
 *                highlight: the entry the swatch is dragged over (-1: none)
 *       cur      [r, g, b]  0..1;  hsl [h, s, l]  0..1;  orig [r, g, b]
 *       alpha    getSwatchTransparency (the floater's transparency for the drawn colours)
 *       dragging true while the current colour is dragged from the swatch (the arrow-drag cursor)
 *   "palette" {colors: [[r, g, b, a] x 64]}  the colour table's ColorPaletteEntry01..64, while the renderer owns the
 *            channel, when they changed: the renderer's own colour pickers (Unity windows whose logic is the C#
 *            CrystalFrost.Runtime.UI.Pickers.LLFloaterColorPicker) draw and pick from it
 *
 * The llui picker here serves the llui floaters' swatches (the build floater's); swatches of the renderer's own
 * windows open the renderer's own picker and never reach this floater.
 *
 * Renderer -> library ({"op":"model","channel":"color_picker","action":...}):
 *   "own"      {owns: bool}
 *   "close"    {}  the window's close button: LLFloater::closeFloater (the picker's onClose cancels)
 *   "mouse_at" {event: "down" | "hover" | "up", x, y}  the pointer on the floater itself, in its llui coordinates:
 *              LLFloaterColorPicker::handleMouseDown / handleHover / handleMouseUp (the image, the luminance slider,
 *              the swatch drag and the palette)
 *   "set_palette" {index (0..63), color [r, g, b]}  the renderer's own picker saved a palette entry:
 *              LLUIColorTable::setColor("ColorPaletteEntryNN") as LLFloaterColorPicker::handleMouseUp does
 *   "button" / "mouse" / "commit" / "edit" / "tab"  port/cf_view_mirror.h, by XUI name
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_COLORPICKER_MODEL_H
#define CF_COLORPICKER_MODEL_H

class LLFloater;

namespace cf
{
    namespace color_picker
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the colour picker (it then draws muted and takes no mouse from llui).
        bool rendererOwns();

        // Whether the mouse event now being handled came from the renderer ("mouse_at").
        bool fromRenderer();

        // LLFloaterColorPicker: a picker was shown (it becomes the mirrored one) / is being destroyed.
        void shown(LLFloater* picker);
        void gone(LLFloater* picker);
    }
}

#endif // CF_COLORPICKER_MODEL_H
