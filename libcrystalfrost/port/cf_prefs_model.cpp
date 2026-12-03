/*
 * libcrystalfrost - the preferences' model: the channels "preferences", "prefs_proxy" and "keybind_dialog"
 * (port/cf_prefs_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_prefs_model.h"

#include "cf_dnd_model.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"
#include "seams/cf_prefs_unwired.h"

#include "llfloater.h"
#include "llpanelvoicedevicesettings.h"
#include "llsdserialize.h"
#include "lluicolortable.h"
#include "llvoiceclient.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llframetimer.h"
#include "llsetkeybinddialog.h"
#include "llwindow.h"

#include <sstream>
#include <typeinfo>
#include <string>

namespace cf
{
namespace prefs_ui
{
namespace
{
    bool sOwns = false;
    bool sVoiceDevicesShown = false;

    struct Mirrored
    {
        std::string channel;
        std::string reg;
        bool keepsFocus = false;
        bool publishesUnported = false;
        cf::mirror::ViewMirror mirror;
        LLHandle<LLFloater> floater;
        bool published = false;
        bool visible = false;
        std::string title;
        LLFrameTimer since;
        bool urgent = true;
        std::string voiceBars;

        void forget()
        {
            mirror.setRoot(nullptr);
            floater = LLHandle<LLFloater>();
            published = false;
            title.clear();
        }

        LLFloater* bind()
        {
            LLFloater* f = LLFloaterReg::findInstance(reg);
            if (floater.get() != f)
            {
                forget();
                if (f)
                {
                    floater = f->getHandle();
                    mirror.setUniqueNames(true);
                    mirror.setRoot(f);
                }
            }
            return f;
        }
    };

    constexpr F32 kInterval = 0.1f;

    Mirrored sPrefs;
    Mirrored sProxy;
    Mirrored sKeyBind;

    LLSD unportedOf(Mirrored& m)
    {
        LLSD unported = LLSD::emptyMap();
        for (const auto& [name, view] : m.mirror.named())
        {
            std::string reason;
            if (cf::prefs::redReason(view, reason))
            {
                unported[name] = reason;
            }
        }
        return unported;
    }

    std::string hexOf(const LLColor4& c)
    {
        LLColor4U u(c);
        return llformat("#%02X%02X%02X%02X", u.mV[0], u.mV[1], u.mV[2], u.mV[3]);
    }

    LLSD voiceBarsOf(LLFloater* floater)
    {
        LLSD bars = LLSD::emptyMap();
        LLPanelVoiceDeviceSettings* panel = floater->findChild<LLPanelVoiceDeviceSettings>("device_settings_panel");
        const bool shown = panel && (panel->isInVisibleChain() || sVoiceDevicesShown) && LLVoiceClient::instanceExists()
                           && LLVoiceClient::getInstance()->inTuningMode() && LLVoiceClient::getInstance()->voiceEnabled();
        bars["visible"] = shown;
        if (!shown)
        {
            return bars;
        }
        const S32 num_bars = 5;
        F32 voice_power = LLVoiceClient::getInstance()->tuningGetEnergy() / LLVoiceClient::OVERDRIVEN_POWER_LEVEL;
        S32 discrete_power = llmin(num_bars, llfloor(voice_power * (F32)num_bars + 0.1f));
        LLSD colors = LLSD::emptyArray();
        for (S32 i = 0; i < num_bars; ++i)
        {
            LLColor4 color;
            if (i < discrete_power)
            {
                color = (i >= 3) ? LLUIColorTable::instance().getColor("OverdrivenColor")
                                 : LLUIColorTable::instance().getColor("OutfitGalleryItemSelected");
            }
            else
            {
                color = LLUIColorTable::instance().getColor("PanelFocusBackgroundColor");
            }
            colors.append(hexOf(color));
        }
        bars["outer"] = hexOf(LLColor4::grey);
        bars["colors"] = colors;
        return bars;
    }

    void flushOne(Mirrored& m)
    {
        if (!sOwns)
        {
            return;
        }
        LLFloater* floater = m.bind();
        const bool visible = floater && floater->getVisible() && !floater->isMinimized();
        if (!visible)
        {
            if (m.visible)
            {
                m.visible = false;
                LLSD close = LLSD::emptyMap();
                close["kind"] = "close";
                cf::uimodel::publish(m.channel, close);
            }
            return;
        }
        if (!m.visible)
        {
            m.visible = true;
            m.published = false;
            m.title.clear();
            m.mirror.invalidate();
            LLSD open = LLSD::emptyMap();
            open["kind"] = "open";
            cf::uimodel::publish(m.channel, open);
        }

        if (!m.keepsFocus)
        {
            LLView* focus = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
            if (focus && (focus == floater || focus->hasAncestor(floater)))
            {
                gFocusMgr.setKeyboardFocus(nullptr);
            }
        }

        if (m.published && !m.urgent && m.since.getElapsedTimeF32() < kInterval)
        {
            return;
        }
        m.since.reset();
        m.urgent = false;

        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = floater->getCurrentTitle();
        if (!m.published || title != m.title)
        {
            m.title = title;
            message["title"] = title;
            any = true;
        }
        if (!m.published && m.publishesUnported)
        {
            message["unported"] = unportedOf(m);
            any = true;
        }
        if (&m == &sPrefs)
        {
            LLSD bars = voiceBarsOf(floater);
            std::ostringstream text;
            LLSDSerialize::toNotation(bars, text);
            if (!m.published || text.str() != m.voiceBars)
            {
                m.voiceBars = text.str();
                message["voice_bars"] = bars;
                any = true;
            }
        }
        LLSD widgets = m.mirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        LLSD lists = m.mirror.changedLists();
        LLSD headers = LLSD::emptyMap();
        for (const auto& [name, entry] : llsd::inMap(lists))
        {
            if (entry.has("header"))
            {
                headers[name] = entry["header"];
            }
        }
        if (headers.size() > 0)
        {
            message["lists"] = headers;
            any = true;
        }
        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(m.channel, message);
        }
        for (const auto& [name, entry] : llsd::inMap(lists))
        {
            if (entry.has("rows"))
            {
                LLSD rows = LLSD::emptyMap();
                rows["kind"] = "list";
                rows["list"] = name;
                rows["rows"] = entry["rows"];
                rows["selected"] = entry["selected"];
                cf::uimodel::publish(m.channel, rows);
            }
        }
        m.published = true;
    }

    void flush()
    {
        flushOne(sPrefs);
        flushOne(sProxy);
        flushOne(sKeyBind);
    }

    EMouseClickType clickTypeOf(const std::string& button)
    {
        if (button == "right")   return CLICK_RIGHT;
        if (button == "middle")  return CLICK_MIDDLE;
        if (button == "button4") return CLICK_BUTTON4;
        if (button == "button5") return CLICK_BUTTON5;
        return CLICK_LEFT;
    }

    void onAction(Mirrored& m, const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            sVoiceDevicesShown = false;
            for (Mirrored* each : { &sPrefs, &sProxy, &sKeyBind })
            {
                each->forget();
                each->visible = false;
            }
            return;
        }
        if (!sOwns)
        {
            return;
        }
        LLFloater* floater = m.bind();
        if (!floater)
        {
            return;
        }
        m.urgent = true;
        if (action == "close")
        {
            LLFloater::onClickClose(floater);
        }
        else if (action == "audit")
        {
            LLSD out = LLSD::emptyMap();
            m.mirror.invalidate();
            LLSD widgets = m.mirror.changedWidgets();
            for (const auto& [name, view] : m.mirror.named())
            {
                LLSD entry = LLSD::emptyMap();
                entry["class"] = typeid(*view).name();
                entry["state"] = widgets[name];
                out[name] = entry;
            }
            m.mirror.invalidate();
            m.published = false;
            llofstream file(in["out"].asString().c_str());
            LLSDSerialize::toPrettyNotation(out, file);
        }
        else if (action == "voice_devices")
        {
            LLPanelVoiceDeviceSettings* panel = floater->findChild<LLPanelVoiceDeviceSettings>("device_settings_panel");
            const bool shown = in["shown"].asBoolean();
            if (panel && shown != sVoiceDevicesShown)
            {
                sVoiceDevicesShown = shown;
                if (!panel->isInVisibleChain())
                {
                    panel->onVisibilityChange(shown);
                }
            }
        }
        else if (action == "click")
        {
            if (LLSetKeyBindDialog* dialog = dynamic_cast<LLSetKeyBindDialog*>(floater))
            {
                dialog->handleAnyMouseClick(0, 0, (MASK)in["mask"].asInteger(), clickTypeOf(in["button"].asString()),
                                            in["down"].asBoolean());
            }
        }
        else if (!m.mirror.handleAction(in))
        {
            LL_WARNS("UIModel") << m.channel << ": unknown action " << action << LL_ENDL;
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
    sPrefs.channel = "preferences";
    sPrefs.reg = "preferences";
    sPrefs.publishesUnported = true;
    sProxy.channel = "prefs_proxy";
    sProxy.reg = "prefs_proxy";
    sKeyBind.channel = "keybind_dialog";
    sKeyBind.reg = "keybind_dialog";
    sKeyBind.keepsFocus = true;
    for (Mirrored* m : { &sPrefs, &sProxy, &sKeyBind })
    {
        cf::uimodel::registerHandler(m->channel, [m](const LLSD& in) { onAction(*m, in); });
        cf::dnd::registerResolver(m->channel, [m](const LLSD& target) -> LLView*
        {
            LLFloater* floater = sOwns ? m->bind() : nullptr;
            if (!floater || !floater->getVisible())
            {
                return nullptr;
            }
            return m->mirror.find(target["name"].asString());
        });
    }
    cf::uimodel::registerFlush(&flush);
}

bool rendererOwns()
{
    return sOwns;
}
}
}
