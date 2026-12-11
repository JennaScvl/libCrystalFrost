/*
 * libcrystalfrost - seam for Firestorm's llfloaterchatmentionpicker.h (the @-mention picker).
 *
 * The mention picker floater isn't ported. CF-PORT-NEXT(UI).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LLFLOATERCHATMENTIONPICKER_H
#define LLFLOATERCHATMENTIONPICKER_H

class FSChatParticipants;

class LLFloaterChatMentionPicker
{
public:
    static void updateParticipantSource(FSChatParticipants* source) { }
    static void removeParticipantSource(FSChatParticipants* source) { }
};

#endif // LLFLOATERCHATMENTIONPICKER_H
