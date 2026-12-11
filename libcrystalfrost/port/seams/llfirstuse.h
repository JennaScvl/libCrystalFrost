/*
 * libcrystalfrost - seam for Firestorm's llfirstuse.h (LLFirstUse, the first-use hints).
 *
 * The hint popups (llhints) aren't ported. CF-PORT-NEXT(HINTS).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFIRSTUSE_H
#define LL_LLFIRSTUSE_H

class LLFirstUse
{
public:
    static void otherAvatarChatFirst(bool enable = true) { }
    // CF-CUT(UI): the first-use hints the movement code shows
    static void notMoving(bool enable = true) { }
    static void newInventory(bool enable = true) { }
    static void useOverrideKeys(bool enable = true) { }
    static void useTeleport(bool enable = true) { }
    static void notUsingDestinationGuide(bool enable = true) { }   // process_teleport_start
    static void speak(bool enable = true) { }
    static void sit(bool enable = true) { }
};

#endif // LL_LLFIRSTUSE_H
