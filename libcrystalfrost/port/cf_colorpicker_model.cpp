/*
 * libcrystalfrost - the colour picker's model: the channel "color_picker" (port/cf_colorpicker_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_colorpicker_model.h"

#include "cf_ui_model.h"
#include "cf_view_mirror.h"
#include "llfloatercolorpicker.h"

#include <string>

namespace cf
{
namespace color_picker
{
namespace
{
    const char* CHANNEL = "color_picker";

    bool sOwns = false;
    bool sFromRenderer = false;
    cf::mirror::ViewMirror sMirror;
    LLHandle<LLFloater> sPicker;
    LLHandle<LLFloater> sBound;
    bool sVisible = false;
    bool sPublished = false;
    std::string sTitle;
    std::string sPickerState;

    void forget()
    {
        sMirror.setRoot(nullptr);
        sBound = LLHandle<LLFloater>();
        sPublished = false;
        sTitle.clear();
        sPickerState.clear();
    }

    LLFloaterColorPicker* bind()
    {
        LLFloater* floater = sPicker.get();
        if (sBound.get() != floater)
        {
            forget();
            if (floater)
            {
                sBound = floater->getHandle();
                sMirror.setRoot(floater);
            }
        }
        return dynamic_cast<LLFloaterColorPicker*>(floater);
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
        LLHandle<LLFloater> before = sBound;
        LLFloaterColorPicker* picker = bind();
        const bool visible = picker && picker->getVisible() && !picker->isMinimized();
        if (!visible)
        {
            if (sVisible)
            {
                sVisible = false;
                publishKind("close");
            }
            return;
        }
        if (!sVisible || before.get() != sBound.get())
        {
            sVisible = true;
            publishKind("open");
        }
        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = picker->getCurrentTitle();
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
        LLSD state = picker->rendererState();
        std::string notation = ll_pretty_print_sd(state);
        if (notation != sPickerState)
        {
            sPickerState = notation;
            message["picker"] = state;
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
            sVisible = false;
            forget();
            return;
        }
        if (!sOwns)
        {
            return;
        }
        LLFloaterColorPicker* picker = bind();
        if (!picker)
        {
            return;
        }
        if (action == "close")
        {
            picker->closeFloater();
        }
        else if (action == "mouse_at")
        {
            const std::string event = in["event"].asString();
            const S32 x = in["x"].asInteger();
            const S32 y = in["y"].asInteger();
            sFromRenderer = true;
            if (event == "down")        picker->handleMouseDown(x, y, MASK_NONE);
            else if (event == "hover")  picker->handleHover(x, y, MASK_NONE);
            else if (event == "up")     picker->handleMouseUp(x, y, MASK_NONE);
            sFromRenderer = false;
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
    cf::uimodel::registerHandler(CHANNEL, &onAction);
    cf::uimodel::registerFlush(&flush);
}

bool rendererOwns()
{
    return sOwns;
}

bool fromRenderer()
{
    return sFromRenderer;
}

void shown(LLFloater* picker)
{
    if (picker)
    {
        sPicker = picker->getHandle();
    }
}

void gone(LLFloater* picker)
{
    if (picker && sPicker.get() == picker)
    {
        sPicker = LLHandle<LLFloater>();
    }
}
}
}
