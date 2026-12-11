/*
 * libcrystalfrost - seam for Firestorm's llpanelblockedlist.h (the blocked residents and objects list).
 *
 * The block list panel isn't ported: showing it does nothing. The mute list itself (llmutelist.cpp) is.
 * CF-PORT-NEXT(BLOCKLIST): port llpanelblockedlist.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLPANELBLOCKEDLIST_H
#define LL_LLPANELBLOCKEDLIST_H

#include "lluuid.h"

class LLPanelBlockedList
{
public:
    static void showPanelAndSelect(const LLUUID& idToSelect = LLUUID::null) {}
};

#endif // LL_LLPANELBLOCKEDLIST_H
