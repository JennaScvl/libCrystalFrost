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
        bool initClasses(std::string& error);

        bool initWindow(int width, int height, std::string& error);

        void initWorldUI();

        void update();

        void draw();

        void setWindowSize(int width, int height, float system_ui_size);
        void setModifiers(unsigned int mask);
        void setCursorPosition(int x, int y);
        LLWindow* window();

        void cleanup();
    }
}

#endif
