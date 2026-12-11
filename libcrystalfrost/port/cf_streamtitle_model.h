/*
 * libcrystalfrost - the stream title floater ("fs_streamtitle", FSFloaterStreamTitle) is the renderer's window.
 *
 * Channel "stream_title":
 *   library -> renderer: {kind:"open", toggle, focus}   LLFloaterReg::showInstance / toggleInstance("fs_streamtitle")
 *                        {kind:"close"}                  LLFloaterReg::hideInstance
 *   renderer -> library: action "visible" {visible}      the window opened or closed (the menu item's check mark)
 * The title data itself comes from the C# parcel music (unity/Runtime/Audio, ParcelMusicState), not from here.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

namespace cf
{
    namespace streamtitle
    {
        void init();
        bool isRendererWindow(const std::string& floater_name);
        void showWindow(bool toggle, bool focus);
        void hideWindow();
        bool windowVisible();
    }
}
