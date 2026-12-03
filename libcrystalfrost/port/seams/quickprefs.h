/**
 * libcrystalfrost seam standing in for newview/quickprefs.h.
 *
 * CF-PORT-NEXT(QUICKPREFS): Firestorm's quick preferences floater isn't
 * ported or registered yet, so LLFloaterReg never finds a "quickprefs"
 * instance. The class exists for the toolbar view's typed lookups.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef QUICKPREFS_H
#define QUICKPREFS_H

#include "lltransientdockablefloater.h"

class FloaterQuickPrefs : public LLTransientDockableFloater
{
    friend class LLFloaterReg;

private:
    FloaterQuickPrefs(const LLSD& key) : LLTransientDockableFloater(NULL, true, key) {}

public:
    void dockToToolbarButton() {}
};

#endif // QUICKPREFS_H
