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
#include "lluicolortable.h"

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
    LLHandle<LLFloater> sPicker;    // the mirrored picker (the one shown last)
    LLHandle<LLFloater> sBound;     // the picker the mirror and the published state are of
    bool sVisible = false;
    bool sPublished = false;
    std::string sTitle;
    std::string sPickerState;       // notation of the last "picker"
    std::string sPalette;           // notation of the last "palette"

    // LLFloaterColorPicker::createUI: the palette entries ColorPaletteEntry01..64 (grey when missing)
    LLSD paletteOf()
    {
        LLSD colors = LLSD::emptyArray();
        for (S32 each = 0; each < 16 * 4; ++each)
        {
            const LLColor4 c = LLUIColorTable::instance().getColor(llformat("ColorPaletteEntry%02d", each + 1), LLColor4::grey);
            LLSD e = LLSD::emptyArray();
            e.append(c.mV[VRED]);
            e.append(c.mV[VGREEN]);
            e.append(c.mV[VBLUE]);
            e.append(c.mV[VALPHA]);
            colors.append(e);
        }
        return colors;
    }

    // the palette for the renderer's own colour pickers, when it changed (either picker saves into it)
    void publishPalette()
    {
        LLSD colors = paletteOf();
        std::string notation = ll_pretty_print_sd(colors);
        if (notation == sPalette)
        {
            return;
        }
        sPalette = notation;
        LLSD m = LLSD::emptyMap();
        m["kind"] = "palette";
        m["colors"] = colors;
        cf::uimodel::publish(CHANNEL, m);
    }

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
        publishPalette();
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
            // a new picker: the renderer's window starts again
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
            sPalette.clear();
            forget();
            return;
        }
        if (action == "set_palette")
        {
            // the renderer's own picker: a colour dropped on a palette entry (LLFloaterColorPicker::handleMouseUp:
            // LLUIColorTable::setColor("ColorPaletteEntryNN"), saved with the user's colours)
            const S32 index = in["index"].asInteger();
            const LLSD& c = in["color"];
            if (index >= 0 && index < 16 * 4 && c.size() >= 3)
            {
                LLUIColorTable::instance().setColor(llformat("ColorPaletteEntry%02d", index + 1),
                    LLColor4((F32)c[0].asReal(), (F32)c[1].asReal(), (F32)c[2].asReal(), 1.0f));
            }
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
            // LLFloater::onClickClose: the header's close button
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
