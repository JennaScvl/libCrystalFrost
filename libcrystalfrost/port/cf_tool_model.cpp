/**
 * @file cf_tool_model.cpp
 * @brief libcrystalfrost: the renderer's tool manager, mirrored (channel "tools"; see cf_tool_model.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
 * version 2.1.
 */

#include "llviewerprecompiledheaders.h"

#include "cf_tool_model.h"

#include "cf_ui_model.h"

#include "llfocusmgr.h"
#include "lltool.h"
#include "llviewercontrol.h"
#include "lltoolbrush.h"
#include "lltoolcomp.h"
#include "lltooldraganddrop.h"
#include "lltoolface.h"
#include "lltoolfocus.h"
#include "lltoolgrab.h"
#include "lltoolmgr.h"
#include "lltoolpie.h"
#include "lltoolpipette.h"
#include "lltoolselectland.h"
#include "qtoolalign.h"

#include <string>

namespace cf
{
namespace tools
{
namespace
{
    const std::string CHANNEL = "tools";

    LLTool* sRendererTransient = NULL;   // the transient tool the renderer set (its state's "transient")
    bool sSentCanEdit = false;
    bool sSentEnableGrab = false;
    std::string sSentTransient;
    std::string sSentCaptor;
    bool sSentLibrary = false;

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        LLToolMgr* mgr = LLToolMgr::getInstance();
        if (action == "state")
        {
            LLTool* transient = toolNamed(in["transient"].asString());
            // a library tool's own transient (echoed back) is not the renderer's
            sRendererTransient = (transient && toolName(transient) != sSentTransient) ? transient : NULL;
            mgr->applyRendererState(toolsetNamed(in["toolset"].asString()), toolNamed(in["base"].asString()),
                                    sRendererTransient, toolNamed(in["current"].asString()), in["build"].asBoolean());
        }
        else if (action == "build_mode")
        {
            if (in["on"].asBoolean())
            {
                mgr->rendererEnterBuildMode(in["verify"].asBoolean());
            }
            else
            {
                mgr->rendererLeaveBuildMode();
            }
        }
    }

    // published when it changes: LLToolMgr::canEdit() and a library tool's transient
    void flush()
    {
        const bool can_edit = LLToolMgr::getInstance()->canEdit();
        LLTool* transient = LLToolMgr::getInstance()->getTransientTool();
        const std::string transient_name = (transient && transient != sRendererTransient) ? toolName(transient) : "";
        // the library tool holding the mouse (gFocusMgr's captor): LLToolMgr::getCurrentTool keeps it current
        const std::string captor = toolName(dynamic_cast<LLTool*>(gFocusMgr.getMouseCapture()));
        static LLCachedControl<bool> enable_grab(gSavedSettings, "EnableGrab");
        const bool grab = enable_grab;
        if (sSentLibrary && can_edit == sSentCanEdit && transient_name == sSentTransient && captor == sSentCaptor
            && grab == sSentEnableGrab)
        {
            return;
        }
        sSentLibrary = true;
        sSentCanEdit = can_edit;
        sSentTransient = transient_name;
        sSentCaptor = captor;
        sSentEnableGrab = grab;
        LLSD s;
        s["kind"] = "library";
        s["can_edit"] = can_edit;
        s["transient"] = transient_name;
        s["captor"] = captor;
        s["enable_grab"] = grab;
        cf::uimodel::publish(CHANNEL, s);
    }
}

void request(const std::string& what, const LLSD& value)
{
    LLSD r;
    r["kind"] = "request";
    r["what"] = what;
    r["value"] = value;
    cf::uimodel::publish(CHANNEL, r);
}

void noteLibraryTransient(LLTool* transient)
{
    // flush() publishes the change at the end of the frame
    (void)transient;
}

bool isRendererTransient(LLTool* tool)
{
    return tool && tool == sRendererTransient;
}

std::string toolName(LLTool* tool)
{
    if (!tool) return "";
    if (tool == gToolNull) return "null";
    if (tool == LLToolPie::getInstance()) return "pie";
    if (tool == LLToolCamera::getInstance()) return "camera";
    if (tool == LLToolGrab::getInstance()) return "grab";
    if (tool == LLToolCompTranslate::getInstance()) return "translate";
    if (tool == LLToolCompRotate::getInstance()) return "rotate";
    if (tool == LLToolCompScale::getInstance()) return "scale";
    if (tool == LLToolCompCreate::getInstance()) return "create";
    if (tool == LLToolBrushLand::getInstance()) return "brush_land";
    if (tool == LLToolSelectLand::getInstance()) return "select_land";
    if (tool == LLToolCompInspect::getInstance()) return "inspect";
    if (tool == LLToolCompGun::getInstance()) return "gun";
    if (tool == LLToolFace::getInstance()) return "face";
    if (tool == QToolAlign::getInstance()) return "align";
    if (tool == LLToolPipette::getInstance()) return "pipette";
    if (tool == LLToolDragAndDrop::getInstance()) return "drag_and_drop";
    return "";
}

LLTool* toolNamed(const std::string& name)
{
    if (name.empty()) return NULL;
    if (name == "null") return gToolNull;
    if (name == "pie") return LLToolPie::getInstance();
    if (name == "camera") return LLToolCamera::getInstance();
    if (name == "grab") return LLToolGrab::getInstance();
    if (name == "translate") return LLToolCompTranslate::getInstance();
    if (name == "rotate") return LLToolCompRotate::getInstance();
    if (name == "scale") return LLToolCompScale::getInstance();
    if (name == "create") return LLToolCompCreate::getInstance();
    if (name == "brush_land") return LLToolBrushLand::getInstance();
    if (name == "select_land") return LLToolSelectLand::getInstance();
    if (name == "inspect") return LLToolCompInspect::getInstance();
    if (name == "gun") return LLToolCompGun::getInstance();
    if (name == "face") return LLToolFace::getInstance();
    if (name == "align") return QToolAlign::getInstance();
    if (name == "pipette") return LLToolPipette::getInstance();
    if (name == "drag_and_drop") return LLToolDragAndDrop::getInstance();
    return NULL;
}

std::string toolsetName(LLToolset* toolset)
{
    if (!toolset) return "";
    if (toolset == gBasicToolset) return "basic";
    if (toolset == gCameraToolset) return "camera";
    if (toolset == gMouselookToolset) return "mouselook";
    if (toolset == gFaceEditToolset) return "face_edit";
    if (toolset == gPoserToolset) return "poser";
    return "";
}

LLToolset* toolsetNamed(const std::string& name)
{
    if (name == "basic") return gBasicToolset;
    if (name == "camera") return gCameraToolset;
    if (name == "mouselook") return gMouselookToolset;
    if (name == "face_edit") return gFaceEditToolset;
    if (name == "poser") return gPoserToolset;
    return NULL;
}

void init()
{
    cf::uimodel::registerHandler(CHANNEL, onAction);
    cf::uimodel::registerFlush(flush);
}
}
}
