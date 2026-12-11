/*
 * libcrystalfrost - Firestorm's UI (llui) start-up, in Firestorm's order.
 *
 * The library runs Firestorm's real widget library: LLUI, the strings and
 * colours, notifications, LLUIImageList, the root view, the chat console and
 * main_view.xml's floater view. Nothing draws here; Unity mirrors the widget
 * tree (the UI bridge) and sends input back.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_UI_H
#define CF_UI_H

#include <string>

class LLWindow;

namespace cf
{
    namespace ui
    {
        // llappviewer.cpp, LLAppViewer::initConfiguration() and init(): the skin folders and colours, LLUI, the
        // strings, LLWearableType's translation bridge, notifications and the floater class. Needs the settings
        // and gDirUtilp's app folders. Once per process.
        bool initClasses(std::string& error);

        // llviewerwindow.cpp, the LLViewerWindow constructor and initBase(), their UI part: the (headless)
        // window, the UI images, the root view, the chat console and main_view.xml. After initClasses().
        bool initWindow(int width, int height, std::string& error);

        // llviewerwindow.cpp LLViewerWindow::initWorldUI(), from llstartup.cpp STATE_WORLD_INIT: the IM manager and the
        // toolbars. The first login only (see the .cpp).
        void initWorldUI();

        // llappviewer.cpp LLAppViewer::idle()'s gViewerWindow->updateUI(): hover, tooltips, focus, the console's
        // place. Every frame, before display().
        void update();

        // llviewerwindow.cpp LLViewerWindow::draw() (llviewerdisplay.cpp display() -> render_ui()), recorded into
        // the UI draw list (cf_ui_draw.h). Every frame.
        void draw();

        // The renderer's window: its size in pixels (LLViewerWindow::reshape()) and the system UI scale (the
        // monitor's DPI scale; <= 0 keeps the last), and the modifier keys held (MASK bits).
        void setWindowSize(int width, int height, float system_ui_size);
        void setModifiers(unsigned int mask);
        void setCursorPosition(int x, int y);   // the mouse in window pixels, y up (LLWindow::getCursorPosition())
        LLWindow* window();

        // llviewerwindow.cpp ~LLViewerWindow() / shutdownViews(), the UI part.
        void cleanup();
    }
}

#endif // CF_UI_H
