/*
 * libcrystalfrost - the About floater as a renderer-built Frost Glass window.
 *
 * Firestorm's About floater stays the logic: LLFloaterAbout (port/llfloaterabout.cpp, floater_about.xml, "sl_about")
 * is a real llui floater built from its XUI by its own (ported) class and opened by Firestorm's own code (the Help
 * menu's "About", Floater.Show sl_about). Its Info tab carries the viewer's name, version, channel and source, and LL's
 * disclaimer (LL's Third-Party Viewer Policy 1.g, 5.e.i). Once the renderer owns it ("own"), it draws muted and takes
 * no mouse; the renderer builds the same XUI with the compartment's llui layout, draws it and sends the user's input
 * back.
 *
 * CHANNEL "about", library -> renderer:
 *   "open"   {}  the floater became visible
 *   "close"  {}  the floater was hidden or closed
 *   "state"  (only what changed since the last one)
 *     title    the floater's title
 *     widgets  {<xui name>: {...}}  port/cf_view_mirror.h
 *
 * Renderer -> library ({"op":"model","channel":"about","action":...}):
 *   "own"    {owns: bool, renderer: {vendor, name, memory_mb, api}}  the renderer draws the floater from now on; its
 *            graphics device, which the Info tab lists in place of Firestorm's OpenGL queries
 *   "close"  {}  the user closed the window: LLFloater::closeFloater
 *   "button" / "mouse" / "commit" / "edit"  port/cf_view_mirror.h, by XUI name
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_ABOUT_MODEL_H
#define CF_ABOUT_MODEL_H

namespace cf
{
    namespace about_ui
    {
        // client/cf_ui.cpp: registers the channel and the floater ("sl_about").
        void init();

        // Whether the renderer draws the About floater (it then draws muted and takes no mouse).
        bool rendererOwns();
    }
}

#endif // CF_ABOUT_MODEL_H
