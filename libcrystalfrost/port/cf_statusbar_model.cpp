/*
 * libcrystalfrost - the status bar's model: the channel "statusbar" (port/cf_statusbar_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_statusbar_model.h"

#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llpanelpulldown.h"
#include "llstatusbar.h"
#include "llviewercontrol.h"

namespace cf
{
namespace statusbar
{
const std::string CHANNEL = "statusbar";

namespace
{
    bool sOwns = false;
    cf::mirror::ViewMirror sMirror;
    LLSD sLastSettings;

    bool  sHaveFps = false;
    float sFps = 0.f;
    int   sRefreshRate = -1;
    bool  sFocused = true;
    bool  sVisible = true;

    void flush()
    {
        if (!sOwns || !gStatusBar)
        {
            return;
        }
        if (sMirror.root() != gStatusBar)
        {
            sMirror.setRoot(gStatusBar);
            // the pulldowns are gStatusBar's children but have their own model (port/cf_pulldown_model.h)
            sMirror.setSkip([](LLView* view) { return dynamic_cast<LLPanelPulldown*>(view) != nullptr; });
            sLastSettings = LLSD();
        }
        LLSD message = LLSD::emptyMap();
        LLSD widgets = sMirror.changedWidgets();
        bool any = widgets.size() > 0;
        message["widgets"] = widgets;

        LLSD settings = LLSD::emptyMap();
        settings["menu_search"] = gSavedSettings.getBOOL("MenuSearch");
        settings["omnifilter"] = gSavedSettings.getBOOL("OmnifilterControls");
        settings["show_fps"] = gSavedSettings.getBOOL("FSStatusBarShowFPS");
        for (LLSD::map_const_iterator it = settings.beginMap(); it != settings.endMap(); ++it)
        {
            if (!sLastSettings.has(it->first) || sLastSettings[it->first].asBoolean() != it->second.asBoolean())
            {
                message[it->first] = it->second;
                any = true;
            }
        }
        sLastSettings = settings;

        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(CHANNEL, message);
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["statusbar"].asBoolean();
            sMirror.invalidate();
            sLastSettings = LLSD();
            return;
        }
        if (action == "fps")
        {
            sHaveFps = true;
            sFps = (float)in["fps"].asReal();
            sRefreshRate = in["refresh_rate"].asInteger();
            sFocused = in["focused"].asBoolean();
            sVisible = in["visible"].asBoolean();
            return;
        }
        if (!sOwns)
        {
            return;
        }
        if (!sMirror.handleAction(in))
        {
            LL_WARNS("UIModel") << "statusbar: unknown action " << action << LL_ENDL;
        }
    }
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    cf::uimodel::registerHandler(CHANNEL, &onAction);
    cf::uimodel::registerFlush(&flush);
}

bool rendererOwnsStatusBar()
{
    return sOwns;
}

LLView* makeParent(LLView* status_bar_container)
{
    LLView* parent = cf::mirror::makeMutedParent(status_bar_container, "status_bar_parent", [] { return sOwns; });
    status_bar_container->sendChildToBack(parent);
    return parent;
}

bool rendererFrameRate(float& fps, int& refresh_rate, bool& focused, bool& visible)
{
    fps = sFps;
    refresh_rate = sRefreshRate;
    focused = sFocused;
    visible = sVisible;
    return sHaveFps;
}

void reset()
{
    sOwns = false;
    sMirror.setRoot(nullptr);
    sLastSettings = LLSD();
}
}
}
