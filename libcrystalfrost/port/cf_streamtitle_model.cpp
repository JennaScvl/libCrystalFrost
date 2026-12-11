/*
 * libcrystalfrost - the stream title floater as the renderer's window (see cf_streamtitle_model.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_streamtitle_model.h"

#include "cf_ui_model.h"

namespace cf
{
namespace streamtitle
{
namespace
{
    const char* const CHANNEL = "stream_title";
    bool sVisible = false;     // library thread: what the renderer last reported

    void onAction(const LLSD& in)
    {
        if (in["action"].asString() == "visible")
        {
            sVisible = in["visible"].asBoolean();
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
}

bool isRendererWindow(const std::string& floater_name)
{
    return floater_name == "fs_streamtitle";
}

void showWindow(bool toggle, bool focus)
{
    LLSD message = LLSD::emptyMap();
    message["kind"] = "open";
    message["toggle"] = toggle;
    message["focus"] = focus;
    cf::uimodel::publish(CHANNEL, message);
}

void hideWindow()
{
    LLSD message = LLSD::emptyMap();
    message["kind"] = "close";
    cf::uimodel::publish(CHANNEL, message);
}

bool windowVisible()
{
    return sVisible;
}
}
}
