/**
 * libcrystalfrost seam standing in for newview/llfloateropenobject.h.
 *
 * CF-PORT-NEXT(UI): the Open Object floater (copying an object's contents
 * to inventory) is not ported. LLCatAndWear, which the inventory's
 * move-from-object callback reads, is verbatim. The class is an LLFloater
 * with dirty() for the build floater (LLFloaterTools::dirty() looks the
 * "openobject" instance up; none exists, as the floater isn't registered).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATEROPENOBJECT_H
#define LL_LLFLOATEROPENOBJECT_H

#include "llfloater.h"
#include "lluuid.h"

class LLFloaterOpenObject : public LLFloater
{
public:
    void dirty() {}     // CF-PORT-NEXT(UI): llfloateropenobject.h (refreshes the floater's contents)

    struct LLCatAndWear
    {
        LLUUID mCatID;
        bool mWear;
        bool mFolderResponded;
        bool mReplace;
    };
};

#endif // LL_LLFLOATEROPENOBJECT_H
