/**
 * libcrystalfrost port of newview/llfloatersidepanelcontainer.cpp, verbatim but for the appearance floater parts
 * (CF-CUT(APPEARANCE-UI): floater_my_appearance is Unity's window over the C# port of its panels,
 * unity/Runtime/AppearanceUI; showPanel("appearance", key) asks Unity to open it).
 *
 * @file llfloatersidepanelcontainer.cpp
 * @brief LLFloaterSidePanelContainer class definition
 *
 * $LicenseInfo:firstyear=2011&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2011, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "llfloaterreg.h"
#include "llfloatersidepanelcontainer.h"
#include "../client/cf_ui_draw.h"   // libcrystalfrost: cf::ui::drawlist::Mute
#include "cf_inventory_model.h"     // libcrystalfrost
#include "cf_chat_model.h"          // libcrystalfrost: requestWindow() (the appearance window)
#include <optional>
#include "llnotificationsutil.h"
// CF-CUT(APPEARANCE-UI): #include "llpaneleditwearable.h"

// newview includes
#include "llsidetraypanelcontainer.h"
#include "lltransientfloatermgr.h"
// CF-CUT(APPEARANCE-UI): #include "llpaneloutfitedit.h"
// CF-CUT(APPEARANCE-UI): #include "llsidepanelappearance.h"

//static
const std::string LLFloaterSidePanelContainer::sMainPanelName("main_panel");

// [RLVa:KB] - Checked: 2012-02-07 (RLVa-1.4.5) | Added: RLVa-1.4.5
LLFloaterSidePanelContainer::validate_signal_t LLFloaterSidePanelContainer::mValidateSignal;
// [/RLVa:KB]

LLFloaterSidePanelContainer::LLFloaterSidePanelContainer(const LLSD& key, const Params& params)
:   LLFloater(key, params)
{
    // Prevent transient floaters (e.g. IM windows) from hiding
    // when this floater is clicked.
    LLTransientFloaterMgr::getInstance()->addControlView(LLTransientFloaterMgr::GLOBAL, this);
}

LLFloaterSidePanelContainer::~LLFloaterSidePanelContainer()
{
    LLTransientFloaterMgr::getInstance()->removeControlView(LLTransientFloaterMgr::GLOBAL, this);
}

bool LLFloaterSidePanelContainer::postBuild()
{
    mMainPanel = getChild<LLPanel>(sMainPanelName);
    return true;
}

void LLFloaterSidePanelContainer::onOpen(const LLSD& key)
{
    mMainPanel->onOpen(key);
}

void LLFloaterSidePanelContainer::closeFloater(bool app_quitting)
{
    // CF-CUT(APPEARANCE-UI): the "appearance" floater is Unity's: closing its wearable editor and showing the
    // outfits panel is the C# port's (AppearanceFloater.onClose -> LLSidepanelAppearance.onFloaterClosed).

    LLFloater::closeFloater(app_quitting);

    // <FS:Ansariel> Special secondary inventory floaters
    //if (getInstanceName() == "inventory" && !getKey().isUndefined())
    if ((getInstanceName() == "inventory" && !getKey().isUndefined()) || getInstanceName() == "secondary_inventory")
    // </FS:Ansariel>
    {
        destroy();
    }
}

void LLFloaterSidePanelContainer::onClickCloseBtn(bool app_quitting)
{
    // CF-CUT(APPEARANCE-UI): the "appearance" floater is Unity's (its close goes through the C# port).

    closeFloater();
}

void LLFloaterSidePanelContainer::onCloseMsgCallback(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (0 == option)
    {
        closeFloater();
    }
}

LLFloater* LLFloaterSidePanelContainer::getTopmostInventoryFloater()
{
    LLFloater* topmost_floater = NULL;
    S32 z_min = S32_MAX;

    LLFloaterReg::const_instance_list_t& inst_list = LLFloaterReg::getFloaterList("inventory");
    // <FS:Ansariel> Fix for sharing inventory when multiple inventory floaters are open:
    //               For the secondary floaters, we have registered those as
    //               "secondary_inventory" in LLFloaterReg, so we have to add those
    //               instances to the instance list!
    //for (LLFloaterReg::const_instance_list_t::const_iterator iter = inst_list.begin(); iter != inst_list.end(); ++iter)
    LLFloaterReg::const_instance_list_t& inst_list_secondary = LLFloaterReg::getFloaterList("secondary_inventory");
    LLFloaterReg::instance_list_t combined_list;
    combined_list.insert(combined_list.end(), inst_list.begin(), inst_list.end());
    combined_list.insert(combined_list.end(), inst_list_secondary.begin(), inst_list_secondary.end());
    for (LLFloaterReg::instance_list_t::const_iterator iter = combined_list.begin(); iter != combined_list.end(); ++iter)
    // </FS:Ansariel>
    {
        LLFloater* inventory_floater = (*iter);

        if (inventory_floater && inventory_floater->getVisible())
        {
            S32 z_order = gFloaterView->getZOrder(inventory_floater);
            if (z_order < z_min)
            {
                z_min = z_order;
                topmost_floater = inventory_floater;
            }
        }
    }
    return topmost_floater;
}

LLPanel* LLFloaterSidePanelContainer::openChildPanel(std::string_view panel_name, const LLSD& params)
{
    LLView* view = findChildView(panel_name, true);
    if (!view)
        return NULL;

    if (!getVisible())
    {
        openFloater();
    }
    else if (!hasFocus())
    {
        setFocus(true);
    }

    LLPanel* panel = NULL;

    LLSideTrayPanelContainer* container = dynamic_cast<LLSideTrayPanelContainer*>(view->getParent());
    if (container)
    {
        container->openPanel(panel_name, params);
        panel = container->getCurrentPanel();
    }
    else if ((panel = dynamic_cast<LLPanel*>(view)) != NULL)
    {
        panel->onOpen(params);
    }

    return panel;
}

// [RLVa:KB] - Checked: 2012-02-07 (RLVa-1.4.5) | Added: RLVa-1.4.5
bool LLFloaterSidePanelContainer::canShowPanel(std::string_view floater_name, const LLSD& key)
{
    return mValidateSignal(floater_name, sMainPanelName, key);
}

bool LLFloaterSidePanelContainer::canShowPanel(std::string_view floater_name, std::string_view panel_name, const LLSD& key)
{
    return mValidateSignal(floater_name, panel_name, key);
}
// [/RLVa:KB]

// libcrystalfrost: the "appearance" floater is Unity's (CF-CUT(APPEARANCE-UI)): LLFloaterReg::showInstance and the
// main panel's onOpen(key) are the C# port's (AppearanceFloater.showPanel(type)); RLVa's checks stay here.
static bool cf_show_appearance(std::string_view floater_name, std::string_view panel_name, const LLSD& key)
{
    if (floater_name != "appearance")
    {
        return false;
    }
    if (LLFloaterReg::canShowInstance(floater_name, key) && LLFloaterSidePanelContainer::canShowPanel(floater_name, panel_name, key))
    {
        LLSD message = LLSD().with("kind", "open");
        if (key.has("type"))
        {
            message["type"] = key["type"];
        }
        cf::chat::requestWindow("appearance", message);
    }
    return true;
}

void LLFloaterSidePanelContainer::showPanel(std::string_view floater_name, const LLSD& key)
{
    if (cf_show_appearance(floater_name, sMainPanelName, key))
    {
        return;
    }
    LLFloaterSidePanelContainer* floaterp = LLFloaterReg::getTypedInstance<LLFloaterSidePanelContainer>(floater_name);
//  if (floaterp)
// [RLVa:KB] - Checked: 2013-04-16 (RLVa-1.4.8)
    if ( (floaterp) && ((floaterp->getVisible()) || (LLFloaterReg::canShowInstance(floater_name, key))) && (canShowPanel(floater_name, key)) )
// [/RLVa:KB]
    {
        floaterp->openChildPanel(sMainPanelName, key);
    }
}

void LLFloaterSidePanelContainer::showPanel(std::string_view floater_name, std::string_view panel_name, const LLSD& key)
{
    if (cf_show_appearance(floater_name, panel_name, key))
    {
        return;
    }
    LLFloaterSidePanelContainer* floaterp = LLFloaterReg::getTypedInstance<LLFloaterSidePanelContainer>(floater_name);
//  if (floaterp)
// [RLVa:KB] - Checked: 2013-04-16 (RLVa-1.4.8)
    if ( (floaterp) && ((floaterp->getVisible()) || (LLFloaterReg::canShowInstance(floater_name, key))) && (canShowPanel(floater_name, panel_name, key)) )
// [/RLVa:KB]
    {
        floaterp->openChildPanel(panel_name, key);
    }
}

LLPanel* LLFloaterSidePanelContainer::getPanel(std::string_view floater_name, std::string_view panel_name)
{
    LLFloaterSidePanelContainer* floaterp = LLFloaterReg::getTypedInstance<LLFloaterSidePanelContainer>(floater_name);
    if (floaterp)
    {
        if (panel_name == sMainPanelName)
        {
            return floaterp->mMainPanel;
        }
        else
        {
            return floaterp->findChild<LLPanel>(panel_name, true);
        }
    }

    return NULL;
}

LLPanel* LLFloaterSidePanelContainer::findPanel(std::string_view floater_name, std::string_view panel_name)
{
    LLFloaterSidePanelContainer* floaterp = LLFloaterReg::findTypedInstance<LLFloaterSidePanelContainer>(floater_name);
    if (floaterp)
    {
        if (panel_name == sMainPanelName)
        {
            return floaterp->mMainPanel;
        }
        else
        {
            return floaterp->findChild<LLPanel>(panel_name, true);
        }
    }

    return NULL;
}

// libcrystalfrost: muted, and no mouse or drops from llui, while the renderer draws the floater
// (port/cf_inventory_model.h)
void LLFloaterSidePanelContainer::draw()
{
    std::optional<cf::ui::drawlist::Mute> mute;
    if (cf::inventory::rendererOwns(this))
    {
        mute.emplace();
    }
    LLFloater::draw();
}

#define CF_INV_MOUSE(call) (!cf::inventory::rendererOwns(this) && LLFloater::call)
bool LLFloaterSidePanelContainer::handleMouseDown(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleMouseDown(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleMouseUp(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleMouseUp(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleHover(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleHover(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleRightMouseDown(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleRightMouseDown(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleRightMouseUp(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleRightMouseUp(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleDoubleClick(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleDoubleClick(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleScrollWheel(S32 x, S32 y, S32 clicks) { return CF_INV_MOUSE(handleScrollWheel(x, y, clicks)); }
bool LLFloaterSidePanelContainer::handleToolTip(S32 x, S32 y, MASK mask) { return CF_INV_MOUSE(handleToolTip(x, y, mask)); }
bool LLFloaterSidePanelContainer::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type,
                                                    void* cargo_data, EAcceptance* accept, std::string& tooltip_msg)
{
    return CF_INV_MOUSE(handleDragAndDrop(x, y, mask, drop, cargo_type, cargo_data, accept, tooltip_msg));
}
#undef CF_INV_MOUSE
