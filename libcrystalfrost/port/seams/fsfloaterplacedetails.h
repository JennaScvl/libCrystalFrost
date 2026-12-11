/**
 * libcrystalfrost seam standing in for newview/fsfloaterplacedetails.h.
 *
 * CF-PORT-NEXT(UI): Firestorm's place details floater is not ported.
 * showPlaceDetails() is verbatim: it opens the floater (or the places side
 * panel) by name, which LLFloaterReg warns about while it is not registered.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_FLOATERPLACEDETAILS_H
#define FS_FLOATERPLACEDETAILS_H

#include "llfloaterreg.h"
#include "llfloatersidepanelcontainer.h"
#include "llsd.h"
#include "llviewercontrol.h"

class FSFloaterPlaceDetails
{
public:
    // fsfloaterplacedetails.cpp, verbatim
    static void showPlaceDetails(const LLSD& key)
    {
        if (gSavedSettings.getBOOL("FSUseStandalonePlaceDetailsFloater"))
        {
            LLFloaterReg::showInstance("fs_placedetails", key);
        }
        else
        {
            LLFloaterSidePanelContainer::showPanel("places", key);
        }
    }
};

#endif // FS_FLOATERPLACEDETAILS_H
