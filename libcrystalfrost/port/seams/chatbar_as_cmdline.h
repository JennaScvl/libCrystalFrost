/*
 * libcrystalfrost - seam for Firestorm's chatbar_as_cmdline.h (the chat bar commands).
 *
 * Firestorm's chat-bar commands (FSCmdLine*: "/cc", "gtp", "rezplat", ...) aren't
 * ported: only Crystal Frost's own commands (cf_cmd_line_chat) are taken; every other line is sent as chat.
 * CF-PORT-NEXT(CHATCMD): port chatbar_as_cmdline.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CHATBAR_AS_CMDLINE_H
#define CHATBAR_AS_CMDLINE_H

#include "llchat.h"
#include "lluuid.h"

#include <string_view>

// true: the text is chat to send (Firestorm returns false when a command consumed it)
// libcrystalfrost: Crystal Frost's own commands (cf_avatar_export.cpp: /exportavatar, /importavatar)
bool cf_cmd_line_chat(std::string_view revised_text);
inline bool cmd_line_chat(std::string_view revised_text, EChatType type, bool from_gesture = false)
{
    return from_gesture || cf_cmd_line_chat(revised_text);
}
// true: the owner-say message was a command-line package and is consumed. CF-PORT-NEXT(CMDLINE): none are recognised yet
inline bool cmdline_packager(std::string_view message, const LLUUID& fromID, const LLUUID& ownerID) { return false; }

#endif // CHATBAR_AS_CMDLINE_H
