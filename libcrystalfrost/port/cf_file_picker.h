/*
 * libcrystalfrost - the OS file picker, opened by the renderer (Firestorm's LLFilePickerThread, llviewermenufile.cpp).
 *
 * Firestorm runs the system's file dialog on a thread of its own and calls back on the main thread
 * (LLFilePickerReplyThread). Here the renderer owns the window: the library asks it to pick, and Unity opens the
 * dialog on a thread it spawns, so neither Unity's main thread nor the library's thread waits on it. The answer
 * comes back as an action; the callbacks run on the library's thread.
 *
 * CHANNEL "file_picker", library -> renderer:
 *   "open"  {id, save (bool), multiple (bool), filter (the ELoadFilter / ESaveFilter value), extensions (the
 *           file types it takes, space separated, e.g. "tga bmp jpg jpeg png"; "" for any), label (what the
 *           filter is called, e.g. "Images"), proposed_name (save only)}
 *
 * Renderer -> library ({"op":"model","channel":"file_picker","action":...}):
 *   "picked"     {id, files: [path, ...]}  the user chose (one path for a save or a single pick)
 *   "cancelled"  {id}                      the user closed the dialog (Firestorm's failure callback runs)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_FILE_PICKER_H
#define CF_FILE_PICKER_H

#include "llfilepicker.h"

#include <functional>
#include <string>
#include <vector>

namespace cf
{
    namespace file_picker
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        typedef std::function<void(const std::vector<std::string>& files)> done_t;

        // Asks the renderer for a file to open (or several); done gets the paths, cancelled runs when the user
        // gives up (either may be empty).
        void open(LLFilePicker::ELoadFilter filter, bool multiple, done_t done, std::function<void()> cancelled);
        // ... or for a file to save to.
        void save(LLFilePicker::ESaveFilter filter, const std::string& proposed_name, done_t done,
                  std::function<void()> cancelled);
    }
}

#endif // CF_FILE_PICKER_H
