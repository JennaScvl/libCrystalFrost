/**
 * libcrystalfrost seam standing in for newview/llsidepaneltaskinfo.h.
 *
 * CF-PORT-NEXT(UI): the object properties panel is not ported. The inventory side panel only includes
 * the header.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLSIDEPANELTASKINFO_H
#define LL_LLSIDEPANELTASKINFO_H

#include "llpanel.h"

// llsidepaneltaskinfo.h: no panel is ever active here (CF-PORT-NEXT(UI))
class LLSidepanelTaskInfo : public LLPanel
{
public:
    static LLSidepanelTaskInfo* getActivePanel() { return nullptr; }
    void dirty() {}
};


#endif // LL_LLSIDEPANELTASKINFO_H
