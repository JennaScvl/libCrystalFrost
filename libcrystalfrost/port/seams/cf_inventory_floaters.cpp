/**
 * libcrystalfrost: the multi-floater hosts the inventory opens for several selected items
 * (llfloatermarketplacelistings.cpp LLMultiItemProperties, llfloaterproperties.cpp LLMultiProperties), verbatim, and
 * the gallery panel stand-in's registration (seams/llinventorygallery.h). The floaters they host are not ported yet
 * (see the seam headers). LLMultiPreview (llpreview.cpp) is ported in port/llpreview.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llfloatermarketplacelistings.h"
#include "llfloaterproperties.h"
#include "llfloaterreg.h"
#include "llinventorygallery.h"
#include "llpreview.h"
#include "lltrans.h"
#include "llviewerwindow.h"

#include "lllandmarklist.h"
#include "llfavoritesbar.h"
#include "llviewerinventory.h"

// AddFavoriteLandmarkCallback::fire: port/llfavoritesbar.cpp (ported with the navigation bar)

// gLandmarkList: port/lllandmarklist.cpp (ported with the world map)

// llinventorygallery.cpp
static LLPanelInjector<LLInventoryGallery> t_inventory_gallery("inventory_gallery");

// llpreview.cpp: LLMultiPreview is ported (port/llpreview.cpp)

// llfloatermarketplacelistings.cpp
LLMultiItemProperties::LLMultiItemProperties(const LLSD& key)
    : LLMultiFloater(LLSD())
{
    // start with a small rect in the top-left corner ; will get resized
    LLRect rect;
    rect.setLeftTopAndSize(0, gViewerWindow->getWindowHeightScaled(), 350, 350);
    setRect(rect);
    LLFloater* last_floater = LLFloaterReg::getLastFloaterInGroup(key.asString());
    if (last_floater)
    {
        stackWith(*last_floater);
    }
    setTitle(LLTrans::getString("MultiPropertiesTitle"));
    buildTabContainer();
    // <FS:Ansariel> Center multifloater on screen
    center();
}

// llfloaterproperties.cpp
LLMultiProperties::LLMultiProperties()
    : LLMultiFloater(LLSD())
{
    // start with a small rect in the top-left corner ; will get resized
    LLRect rect;
    rect.setLeftTopAndSize(0, gViewerWindow->getWindowHeightScaled(), 350, 350);
    setRect(rect);
    LLFloater* last_floater = LLFloaterReg::getLastFloaterInGroup("properties");
    if (last_floater)
    {
        stackWith(*last_floater);
    }
    setTitle(LLTrans::getString("MultiPropertiesTitle"));
    buildTabContainer();
    // <FS:Ansariel> Center multifloater on screen
    center();
}
