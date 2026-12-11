/*
 * libcrystalfrost - the About floater's model: the channel "about" (port/cf_about_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_about_model.h"

#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llfloater.h"
#include "llfloaterabout.h"
#include "llfloaterreg.h"

#include <string>

namespace cf
{
namespace about_ui
{
namespace
{
    const char* CHANNEL = "about";
    const char* REG = "sl_about";

    bool sOwns = false;
    cf::mirror::ViewMirror sMirror;
    LLHandle<LLFloater> sFloater;
    bool sPublished = false;
    bool sVisible = false;
    std::string sTitle;

    void forget()
    {
        sMirror.setRoot(nullptr);
        sFloater = LLHandle<LLFloater>();
        sPublished = false;
        sVisible = false;
        sTitle.clear();
    }

    LLFloater* bind()
    {
        LLFloater* f = LLFloaterReg::findInstance(REG);
        if (sFloater.get() != f)
        {
            const bool was_visible = sVisible;
            forget();
            sVisible = was_visible;
            if (f)
            {
                sFloater = f->getHandle();
                sMirror.setRoot(f);
            }
        }
        return f;
    }

    void publishKind(const char* kind)
    {
        LLSD m = LLSD::emptyMap();
        m["kind"] = kind;
        cf::uimodel::publish(CHANNEL, m);
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        LLFloater* floater = bind();
        const bool visible = floater && floater->getVisible() && !floater->isMinimized();
        if (!visible)
        {
            if (sVisible)
            {
                sVisible = false;
                publishKind("close");
            }
            return;
        }
        if (!sVisible)
        {
            sVisible = true;
            publishKind("open");
        }

        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = floater->getCurrentTitle();
        if (!sPublished || title != sTitle)
        {
            sTitle = title;
            message["title"] = title;
            any = true;
        }
        LLSD widgets = sMirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(CHANNEL, message);
        }
        sPublished = true;
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            LLFloaterAbout::setRendererInfo(in["renderer"]);
            // bind again: everything is published anew
            forget();
            return;
        }
        if (!sOwns)
        {
            return;
        }
        LLFloater* floater = bind();
        if (!floater)
        {
            return;
        }
        if (action == "close")
        {
            // the window's close button (LLFloater::onClickClose)
            floater->closeFloater();
        }
        else if (!sMirror.handleAction(in))
        {
            LL_WARNS("UIModel") << CHANNEL << ": unknown action " << action << LL_ENDL;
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
    // llviewerfloaterreg.cpp: LLFloaterReg::add("sl_about", "floater_about.xml", ...)
    LLFloaterReg::add(REG, "floater_about.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterAbout>);
    cf::uimodel::registerHandler(CHANNEL, &onAction);
    cf::uimodel::registerFlush(&flush);
}

bool rendererOwns()
{
    return sOwns;
}
}
}
