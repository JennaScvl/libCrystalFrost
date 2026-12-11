/**
 * libcrystalfrost seam standing in for newview/llfloaterobjectweights.h.
 *
 * LLCrossParcelFunctor (whether the selection crosses a parcel or region border: the build floater highlights the
 * selected object's parcel when it doesn't) is Firestorm's, verbatim (seams/llfloaterobjectweights.cpp).
 * CF-PORT-NEXT(UI): the advanced object weights floater ("object_weights", LLFloaterObjectWeights, an
 * LLAccountingCostObserver) is not ported or registered, so no instance exists; the class keeps the two calls the
 * build floater makes on an instance, which do nothing.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATEROBJECTWEIGHTS_H
#define LL_LLFLOATEROBJECTWEIGHTS_H

#include "llfloater.h"

#include "llselectmgr.h"

class LLParcel;
class LLTextBox;

// llfloaterobjectweights.h, verbatim
/**
 * struct LLCrossParcelFunctor
 *
 * A functor that checks whether a bounding box for all
 * selected objects crosses a region or parcel bounds.
 */
struct LLCrossParcelFunctor : public LLSelectedObjectFunctor
{
    /*virtual*/ bool apply(LLViewerObject* obj);

private:
    LLBBox  mBoundingBox;
};


// CF-PORT-NEXT(UI): the floater (see above)
class LLFloaterObjectWeights : public LLFloater
{
public:
    void updateLandImpacts(const LLParcel* parcel);
    void refresh() override;
};

#endif // LL_LLFLOATEROBJECTWEIGHTS_H
