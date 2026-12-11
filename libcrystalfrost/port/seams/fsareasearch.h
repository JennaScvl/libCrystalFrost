/**
 * libcrystalfrost seam standing in for newview/fsareasearch.h.
 *
 * CF-PORT-NEXT(UI): Firestorm area search ("area_search") is not registered, so no instance exists; LLFloater::isActive() is what callers read.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_AREASEARCH_H
#define FS_AREASEARCH_H

#include "llfloater.h"

class FSAreaSearch : public LLFloater
{
public:
    bool isActive() const { return false; }
};

#endif // FS_AREASEARCH_H
