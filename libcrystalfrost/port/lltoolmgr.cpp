/**
 * @file lltoolmgr.cpp
 * @brief LLToolMgr class implementation
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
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

#include "lltoolmgr.h"

#include "lluictrl.h"
#include "llmenugl.h"
#include "llfloaterreg.h"

//#include "llfirstuse.h"
// tools and manipulators
#include "llfloaterinspect.h"
#include "lltool.h"
#include "llmanipscale.h"
#include "llmarketplacefunctions.h"
#include "llselectmgr.h"
#include "lltoolbrush.h"
#include "lltoolcomp.h"
#include "lltooldraganddrop.h"
#include "lltoolface.h"
#include "lltoolfocus.h"
#include "lltoolgrab.h"
#include "lltoolindividual.h"
// CF-CUT(APPEARANCE-UI): #include "lltoolmorph.h" (the appearance editor's hints are Unity's ParamHintStage; nothing here uses it)
#include "lltoolpie.h"
#include "lltoolselectland.h"
// CF-PORT-NEXT(TOOLS): #include "lltoolobjpicker.h" (nothing here uses it)
#include "lltoolpipette.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llviewercontrol.h"
#include "llviewerjoystick.h"
#include "llviewermenu.h"
#include "llviewerparcelmgr.h"
#include "lleventapi.h"
#include "cf_tool_model.h"   // libcrystalfrost: the renderer owns the tools; this is its mirror
// [RLVa:KB] - Checked: RLVa-2.1.0
#include "llfloatertools.h"
#include "rlvactions.h"
// [/RLVa:KB]

// Used when app not active to avoid processing hover.
LLTool*         gToolNull   = NULL;

LLToolset*      gBasicToolset       = NULL;
LLToolset*      gCameraToolset      = NULL;
//LLToolset*        gLandToolset        = NULL;
LLToolset*      gMouselookToolset   = NULL;
LLToolset*      gFaceEditToolset    = NULL;
LLToolset*      gPoserToolset    = nullptr;

/////////////////////////////////////////////////////
// LLToolMgrListener

class LLToolMgrListener: public LLEventAPI
{
public:
    LLToolMgrListener():
        LLEventAPI("LLToolMgr",
                   "LLToolMgr listener for tool management operations")
    {
        add("openBuildFloater",
            "Open the build floater by toggling build mode",
            &LLToolMgrListener::openFloater);
        add("selectTool",
            "Select the specified tool by [\"tool_name\"]. Valid tool names: Focus, Move, Edit, Create, Land",
            &LLToolMgrListener::selectTool);
    }

private:
    void openFloater(const LLSD& event) const
    {
        // libcrystalfrost: the renderer owns the tools: asked, not done
        cf::tools::request("toggle_build_mode", LLSD("build"));
    }

    void selectTool(const LLSD& event) const
    {
        if (!event.has("tool_name"))
        {
            LL_WARNS() << "selectTool: called without tool_name" << LL_ENDL;
            return;
        }

        static const std::unordered_map<std::string, S32> tool_indices = {
            {"focus", 1},
            {"move", 2},
            {"edit", 3},
            {"create", 4},
            {"land", 5}
        };

        const std::string tool_name = utf8str_tolower(event["tool_name"].asString());
        const auto it = tool_indices.find(tool_name);
        if (it == tool_indices.end())
        {
            LL_WARNS() << "selectTool: unknown tool_name: " << std::quoted(tool_name) << LL_ENDL;
            return;
        }

        // libcrystalfrost: the renderer owns the tools: asked, not done (its toolset's selectToolByIndex)
        cf::tools::request("select_tool_index", LLSD(it->second));
    }
};

static LLToolMgrListener sToolMgrListener;

/////////////////////////////////////////////////////
// LLToolMgr

LLToolMgr::LLToolMgr()
    :
    mBaseTool(NULL),
    mSavedTool(NULL),
    mTransientTool( NULL ),
    mOverrideTool( NULL ),
    mSelectedTool( NULL ),
    mCurrentToolset( NULL ),
    mRendererCurrent( NULL ),
    mLocalBase( NULL ),
    mRendererBuildMode( false )
{
    // Not a panel, register these callbacks globally.
    LLUICtrl::EnableCallbackRegistry::currentRegistrar().add("Build.Active", boost::bind(&LLToolMgr::inEdit, this));
    LLUICtrl::EnableCallbackRegistry::currentRegistrar().add("Build.Enabled", boost::bind(&LLToolMgr::canEdit, this));
    LLUICtrl::EnableCallbackRegistry::currentRegistrar().add("Build.EnabledOrActive", boost::bind(&LLToolMgr::buildEnabledOrActive, this));
    // libcrystalfrost: the renderer's menu toggles build mode itself (CF-DEVIATION: here it is only asked)
    LLUICtrl::CommitCallbackRegistry::currentRegistrar().add("Build.Toggle", boost::bind(&LLToolMgr::toggleBuildMode, this, _2));
    LLUICtrl::EnableCallbackRegistry::currentRegistrar().add("Marketplace.Enabled", boost::bind(&LLToolMgr::canAccessMarketplace, this));
    LLUICtrl::CommitCallbackRegistry::currentRegistrar().add("Marketplace.Toggle", boost::bind(&LLToolMgr::toggleMarketplace, this, _2));

    gToolNull = new LLTool(LLStringUtil::null);  // Does nothing
    setCurrentTool(gToolNull);

    gBasicToolset       = new LLToolset();
    gCameraToolset      = new LLToolset();
//  gLandToolset        = new LLToolset();
    gMouselookToolset   = new LLToolset();
    gFaceEditToolset    = new LLToolset();
    gPoserToolset       = new LLToolset();
    gPoserToolset->setShowFloaterTools(false);
    gMouselookToolset->setShowFloaterTools(false);
    gFaceEditToolset->setShowFloaterTools(false);
}

void LLToolMgr::initTools()
{
    static bool initialized = false;
    if(initialized)
    {
        return;
    }
    initialized = true;
    gBasicToolset->addTool( LLToolPie::getInstance() );
    gBasicToolset->addTool( LLToolCamera::getInstance() );
    gCameraToolset->addTool( LLToolCamera::getInstance() );
    gBasicToolset->addTool( LLToolGrab::getInstance() );
    gBasicToolset->addTool( LLToolCompTranslate::getInstance() );
    gBasicToolset->addTool( LLToolCompCreate::getInstance() );
    gBasicToolset->addTool( LLToolBrushLand::getInstance() );
    gMouselookToolset->addTool( LLToolCompGun::getInstance() );
    gBasicToolset->addTool( LLToolCompInspect::getInstance() );
    gFaceEditToolset->addTool( LLToolCamera::getInstance() );
    // CF-PORT-NEXT(POSER): gPoserToolset->addTool( FSToolCompPose::getInstance() );
    // CF-PORT-NEXT(POSER): gPoserToolset->addTool( FSToolCompPoseTranslate::getInstance() );

    // On startup, use "select" tool
    setCurrentToolset(gBasicToolset);

    gBasicToolset->selectTool( LLToolPie::getInstance() );
}

LLToolMgr::~LLToolMgr()
{
    delete gBasicToolset;
    gBasicToolset = NULL;

    delete gMouselookToolset;
    gMouselookToolset = NULL;

    delete gFaceEditToolset;
    gFaceEditToolset = NULL;

    delete gCameraToolset;
    gCameraToolset = NULL;

    delete gToolNull;
    gToolNull = NULL;
}

bool LLToolMgr::usingTransientTool()
{
    return mTransientTool != nullptr;
}

// libcrystalfrost: the renderer decides the toolset (unity/Runtime/Tools/LLToolMgr.cs); a library caller only asks.
// The ones that were the renderer's triggers (the camera modes, the build floater, the menus) are cut where they were.
void LLToolMgr::setCurrentToolset(LLToolset* current)
{
    if (!current)
        return;
    cf::tools::request("set_toolset", LLSD(cf::tools::toolsetName(current)));
}

LLToolset* LLToolMgr::getCurrentToolset()
{
    return mCurrentToolset;
}

// libcrystalfrost: a library tool choosing a tool in its own event (LLToolPie -> LLToolGrab, LLToolGrab returning to
// gGrabTransientTool, LLToolCompGun -> its grab): held here, over the renderer's choice, until it hands back the
// renderer's base tool. CF-PORT-NEXT(TOOLS-CS): these tools become the renderer's and this goes.
void LLToolMgr::setCurrentTool( LLTool* tool )
{
    if (mTransientTool)
    {
        mTransientTool = NULL;
    }

    mLocalBase = (tool == mBaseTool) ? NULL : tool;
    updateToolStatus();

    mSavedTool = NULL;
}

// libcrystalfrost: the renderer's current tool (it applies the keyboard override with its own keys), under the
// library tools' own transient and in-event choices, and a tool holding the mouse stays.
LLTool* LLToolMgr::getCurrentTool()
{
    LLTool* cur_tool = NULL;
    // always use transient tools if available
    if (mTransientTool)
    {
        mOverrideTool = NULL;
        cur_tool = mTransientTool;
    }
    // tools currently grabbing mouse input will stay active
    else if (mSelectedTool && mSelectedTool->hasMouseCapture())
    {
        cur_tool = mSelectedTool;
    }
    else if (mLocalBase)
    {
        mOverrideTool = NULL;
        cur_tool = mLocalBase;
    }
    else
    {
        mOverrideTool = (mRendererCurrent != mBaseTool) ? mRendererCurrent : NULL;
        cur_tool = mRendererCurrent ? mRendererCurrent : mBaseTool;
    }

    LLTool* prev_tool = mSelectedTool;
    // Set the selected tool to avoid infinite recursion
    mSelectedTool = cur_tool;

    //update tool selection status
    if (prev_tool != cur_tool)
    {
        if (prev_tool)
        {
            prev_tool->handleDeselect();
        }
        if (cur_tool)
        {
            if (    LLToolCompInspect::getInstance()->isToolCameraActive()
                &&  prev_tool == LLToolCamera::getInstance()
                &&  cur_tool == LLToolPie::getInstance() )
            {
                LLFloaterInspect * inspect_instance = LLFloaterReg::getTypedInstance<LLFloaterInspect>("inspect");
                if(inspect_instance && inspect_instance->getVisible())
                {
                    setTransientTool(LLToolCompInspect::getInstance());
                }
            }
            else
            {
                cur_tool->handleSelect();
            }
        }
    }

    return mSelectedTool;
}

LLTool* LLToolMgr::getBaseTool()
{
    return mBaseTool;
}

void LLToolMgr::updateToolStatus()
{
    // call getcurrenttool() to calculate active tool and call handleSelect() and handleDeselect() immediately
    // when active tool changes
    getCurrentTool();
}

bool LLToolMgr::inEdit()
{
    return mBaseTool != LLToolPie::getInstance() && mBaseTool != gToolNull;
}

bool LLToolMgr::canEdit()
{
// [RLVa:KB] - Patch: RLVa-2.1.0
    return LLViewerParcelMgr::getInstance()->allowAgentBuild() && RlvActions::canBuild();
// [/RLVa:KB]
//  return LLViewerParcelMgr::getInstance()->allowAgentBuild();
}

bool LLToolMgr::buildEnabledOrActive()
{
    return LLFloaterReg::instanceVisible("build") || canEdit();
}

void LLToolMgr::toggleBuildMode(const LLSD& sdname)
{
//  const std::string& param = sdname.asString();
//
//  LLFloaterReg::toggleInstanceOrBringToFront("build");
//  if (param == "build" && !canEdit())
//  {
//      return;
//  }
//
//  bool build_visible = LLFloaterReg::instanceVisible("build");
//  if (build_visible)
//  {
// [RLVa:KB] - Checked: RLVa-2.1.0
    // libcrystalfrost: the renderer owns build mode: asked, not done
    cf::tools::request("toggle_build_mode", sdname);
}

// libcrystalfrost: the renderer owns build mode: asked, not done
void LLToolMgr::enterBuildMode(bool verify_canedit /*=false*/)
{
    cf::tools::request("enter_build_mode", LLSD(verify_canedit));
}

// libcrystalfrost: LLToolMgr::enterBuildMode, run when the renderer entered build mode: all but the tool, which the
// renderer selected (setCurrentToolset(gBasicToolset); selectTool(LLToolCompCreate))
void LLToolMgr::rendererEnterBuildMode(bool verify_canedit)
{
    mRendererBuildMode = true;
    if (!gFloaterTools)
        return;
    if (!gFloaterTools->isShown())
        gFloaterTools->openFloater();
    if (!gFloaterTools->isFrontmost())
        gFloaterTools->setVisibleAndFrontmost(true);

    if (verify_canedit && !canEdit())
    {
        return;
    }

    {
// [/RLVa:KB]
        ECameraMode camMode = gAgentCamera.getCameraMode();
        if (CAMERA_MODE_MOUSELOOK == camMode || CAMERA_MODE_CUSTOMIZE_AVATAR == camMode)
        {
            // pull the user out of mouselook or appearance mode when entering build mode
            handle_reset_view();
        }

        if (gSavedSettings.getBOOL("EditCameraMovement"))
        {
            // camera should be set
            if (LLViewerJoystick::getInstance()->getOverrideCamera())
            {
                handle_toggle_flycam();
            }

            if (gAgentCamera.getFocusOnAvatar())
            {
                // zoom in if we're looking at the avatar
                gAgentCamera.setFocusOnAvatar(false, ANIMATE);
                gAgentCamera.setFocusGlobal(gAgent.getPositionGlobal() + 2.0 * LLVector3d(gAgent.getAtAxis()));
                gAgentCamera.cameraZoomIn(0.666f);
                gAgentCamera.cameraOrbitOver( 30.f * DEG_TO_RAD );
            }
        }


        // libcrystalfrost: the renderer's: setCurrentToolset(gBasicToolset); selectTool(LLToolCompCreate)

        // Could be first use
        //LLFirstUse::useBuild();

        gAgentCamera.resetView(false);

        // avoid spurious avatar movements
        LLViewerJoystick::getInstance()->setNeedsReset();

    }
// [RLVa:KB] - Checked: RLVa-2.1.0
}
// [/RLVa:KB]
//  else
// [RLVa:KB] - Checked: RLVa-2.1.0
// libcrystalfrost: the renderer owns build mode: asked, not done
void LLToolMgr::leaveBuildMode()
{
    cf::tools::request("leave_build_mode", LLSD());
}

// libcrystalfrost: LLToolMgr::leaveBuildMode, run when the renderer left build mode
void LLToolMgr::rendererLeaveBuildMode()
{
    mRendererBuildMode = false;
    if ( (!gFloaterTools) || (!gFloaterTools->getVisible()) )
    {
        return;
    }

    gFloaterTools->closeFloater();
// [/RLVa:KB]
    {
        if (gSavedSettings.getBOOL("EditCameraMovement"))
        {
            // just reset the view, will pull us out of edit mode
            handle_reset_view();
        }
        else
        {
            // manually disable edit mode, but do not affect the camera
            gAgentCamera.resetView(false);
            LLFloaterReg::hideInstance("build");
            gViewerWindow->showCursor();
        }
        // avoid spurious avatar movements pulling out of edit mode
        LLViewerJoystick::getInstance()->setNeedsReset();
    }

}

bool LLToolMgr::inBuildMode()
{
    // when entering mouselook inEdit() immediately returns true before
    // cameraMouselook() actually starts returning true.  Also, appearance edit
    // sets build mode to true, so let's exclude that.
    bool b=(inEdit()
            && !gAgentCamera.cameraMouselook()
            && mCurrentToolset != gFaceEditToolset);

    return b;
}

bool LLToolMgr::canAccessMarketplace()
{
    return (LLMarketplaceData::instance().getSLMStatus() != MarketplaceStatusCodes::MARKET_PLACE_NOT_MIGRATED_MERCHANT);
}

void LLToolMgr::toggleMarketplace(const LLSD& sdname)
{
    const std::string& param = sdname.asString();

    if ((param != "marketplace") || !canAccessMarketplace())
    {
        return;
    }

    LLFloaterReg::toggleInstanceOrBringToFront("marketplace_listings");
}

void LLToolMgr::setTransientTool(LLTool* tool)
{
    if (!tool)
    {
        clearTransientTool();
    }
    else
    {
        if (mTransientTool)
        {
            mTransientTool = NULL;
        }

        mTransientTool = tool;
    }

    updateToolStatus();
    cf::tools::noteLibraryTransient(mTransientTool);   // libcrystalfrost: the renderer's state shows it
}

void LLToolMgr::clearTransientTool()
{
    if (mTransientTool)
    {
        mTransientTool = NULL;
        if (!mBaseTool)
        {
            LL_WARNS() << "mBaseTool is NULL" << LL_ENDL;
        }
    }
    updateToolStatus();
    cf::tools::noteLibraryTransient(mTransientTool);   // libcrystalfrost: the renderer's state shows it
}


void LLToolMgr::onAppFocusLost()
{
    if (LLApp::isExiting())
        return;

    if (mSelectedTool)
    {
        mSelectedTool->handleDeselect();
    }
    updateToolStatus();
}

void LLToolMgr::onAppFocusGained()
{
    if (mSelectedTool)
    {
        mSelectedTool->handleSelect();
    }
    updateToolStatus();
}

void LLToolMgr::clearSavedTool()
{
    mSavedTool = NULL;
}

// libcrystalfrost: the renderer's state (port/cf_tool_model.cpp "state"). Its toolset's selected tool is its base
// tool; a change of the base drops the library tools' own choice (mLocalBase).
void LLToolMgr::applyRendererState(LLToolset* toolset, LLTool* base, LLTool* transient, LLTool* current, bool build)
{
    if (toolset)
    {
        mCurrentToolset = toolset;
        toolset->mSelectedTool = base;
    }
    if (base != mBaseTool)
    {
        mLocalBase = NULL;
    }
    mBaseTool = base;
    mRendererCurrent = current;
    // the renderer's transient tool (the library's own transient is the library's, kept)
    if (transient && transient != mTransientTool)
    {
        mTransientTool = transient;
    }
    else if (!transient && mTransientTool && cf::tools::isRendererTransient(mTransientTool))
    {
        mTransientTool = NULL;
    }
    mRendererBuildMode = build;
    updateToolStatus();
}

/////////////////////////////////////////////////////
// LLToolset

void LLToolset::addTool(LLTool* tool)
{
    mToolList.push_back( tool );
    if( !mSelectedTool )
    {
        mSelectedTool = tool;
    }
}


void LLToolset::selectTool(LLTool* tool)
{
    mSelectedTool = tool;
    LLToolMgr::getInstance()->setCurrentTool( mSelectedTool );
}


void LLToolset::selectToolByIndex( S32 index )
{
    LLTool *tool = (index >= 0 && index < (S32)mToolList.size()) ? mToolList[index] : NULL;
    if (tool)
    {
        mSelectedTool = tool;
        LLToolMgr::getInstance()->setCurrentTool( tool );
    }
}

bool LLToolset::isToolSelected( S32 index )
{
    LLTool *tool = (index >= 0 && index < (S32)mToolList.size()) ? mToolList[index] : NULL;
    return (tool == mSelectedTool);
}


void LLToolset::selectFirstTool()
{
    mSelectedTool = (0 < mToolList.size()) ? mToolList[0] : NULL;
    LLToolMgr::getInstance()->setCurrentTool( mSelectedTool );
}


void LLToolset::selectNextTool()
{
    LLTool* next = NULL;
    for( tool_list_t::iterator iter = mToolList.begin();
         iter != mToolList.end(); )
    {
        LLTool* cur = *iter++;
        if( cur == mSelectedTool && iter != mToolList.end() )
        {
            next = *iter;
            break;
        }
    }

    if( next )
    {
        mSelectedTool = next;
        LLToolMgr::getInstance()->setCurrentTool( mSelectedTool );
    }
    else
    {
        selectFirstTool();
    }
}

void LLToolset::selectPrevTool()
{
    LLTool* prev = NULL;
    for( tool_list_t::reverse_iterator iter = mToolList.rbegin();
         iter != mToolList.rend(); )
    {
        LLTool* cur = *iter++;
        if( cur == mSelectedTool && iter != mToolList.rend() )
        {
            prev = *iter;
            break;
        }
    }

    if( prev )
    {
        mSelectedTool = prev;
        LLToolMgr::getInstance()->setCurrentTool( mSelectedTool );
    }
    else if (mToolList.size() > 0)
    {
        selectToolByIndex((S32)mToolList.size()-1);
    }
}

////////////////////////////////////////////////////////////////////////////


