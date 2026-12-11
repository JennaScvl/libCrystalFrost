/*
 * libcrystalfrost - the voice floaters' model: the channels "voice_controls" and "voice_volume" (port/cf_voice_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_voice_model.h"

#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "fsfloatervoicecontrols.h"
#include "llagent.h"
#include "llavatarlist.h"
#include "llavatarlistitem.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfloatervoicevolume.h"
#include "llimview.h"
#include "lloutputmonitorctrl.h"
#include "lltextbox.h"
#include "llvoiceclient.h"

#include <functional>
#include <map>
#include <string>

namespace cf
{
namespace voice_ui
{
namespace
{
    bool sOwns = false;

    std::string colorHex(const LLColor4& c)
    {
        LLColor4U u(c);
        char buf[16];
        snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", u.mV[VRED], u.mV[VGREEN], u.mV[VBLUE], u.mV[VALPHA]);
        return buf;
    }

    // LLOutputMonitorCtrl::draw: the image it draws (LLVoiceClient::getPowerLevel, Firestorm's centralized voice
    // power level), as the protocol's level: 0 muted, 1 off, 2 on, 3..5 level 1..3; -1 when the indicator is hidden
    S32 levelOf(LLView* indicator, const LLUUID& speaker)
    {
        if (!indicator || !indicator->getVisible() || speaker.isNull() || !LLVoiceClient::instanceExists())
        {
            return -1;
        }
        switch (LLVoiceClient::getInstance()->getPowerLevel(speaker))
        {
            case VPL_MUTED:     return 0;
            case VPL_PTT_Off:   return 1;
            case VPL_PTT_On:    return 2;
            case VPL_Level1:    return 3;
            case VPL_Level2:    return 4;
            case VPL_Level3:    return 5;
            default:            return -1;
        }
    }

    // One of the voice floaters (LLFloaterReg's single instance of its name) and what was last published of it.
    struct Mirrored
    {
        std::string channel;
        std::string reg;
        // the instance to mirror; empty: LLFloaterReg's instance of reg without a key
        std::function<LLFloater*()> find;
        cf::mirror::ViewMirror mirror;
        LLHandle<LLFloater> floater;
        bool published = false;
        bool visible = false;
        std::string title;
        // voice_controls: the speakers list
        std::string listHeader;     // notation of the last "lists" entry
        std::string rows;           // notation of the last rows + selection
        std::map<std::string, S32> levels;

        void forget()
        {
            mirror.setRoot(nullptr);
            floater = LLHandle<LLFloater>();
            published = false;
            visible = false;
            title.clear();
            listHeader.clear();
            rows.clear();
            levels.clear();
        }

        LLFloater* bind()
        {
            LLFloater* f = find ? find() : LLFloaterReg::findInstance(reg);
            if (floater.get() != f)
            {
                forget();
                if (f)
                {
                    floater = f->getHandle();
                    // the avatar list's items are its own (published as the "list" rows)
                    mirror.setSkip([](LLView* view) { return dynamic_cast<LLAvatarList*>(view) != nullptr; });
                    mirror.setRoot(f);
                }
            }
            return f;
        }
    };

    Mirrored sControls;
    Mirrored sVolume;
    Mirrored sIncoming;
    Mirrored sOutgoing;

    LLAvatarList* speakersOf(LLFloater* floater)
    {
        return floater ? floater->findChild<LLAvatarList>("speakers_list") : nullptr;
    }

    LLAvatarListItem* rowOf(LLFloater* floater, const LLSD& row)
    {
        LLAvatarList* list = speakersOf(floater);
        return list ? list->getTypedItemByValue<LLAvatarListItem>(row.asUUID()) : nullptr;
    }

    // voice_controls: the speakers list's header, rows and the indicators' levels
    void publishSpeakers(Mirrored& m, LLFloater* floater, LLSD& message, bool& any)
    {
        LLAvatarList* list = speakersOf(floater);
        if (!list)
        {
            return;
        }

        LLSD header = LLSD::emptyMap();
        header["visible"] = list->getVisible();
        LLTextBox* comment = list->findChild<LLTextBox>("no_items_msg");
        header["comment"] = comment ? comment->getText() : std::string();
        std::string notation = ll_pretty_print_sd(header);
        if (notation != m.listHeader)
        {
            m.listHeader = notation;
            message["lists"]["speakers_list"] = header;
            any = true;
        }

        std::vector<LLPanel*> items;
        list->getItems(items);
        LLSD rows = LLSD::emptyArray();
        LLSD levels = LLSD::emptyMap();
        for (LLPanel* panel : items)
        {
            LLAvatarListItem* item = dynamic_cast<LLAvatarListItem*>(panel);
            if (!item)
            {
                continue;
            }
            const LLUUID id = item->getAvatarId();
            LLSD row = LLSD::emptyMap();
            row["id"] = id.asString();
            row["cols"]["name"] = item->getAvatarName();
            const LLStyle::Params& style = item->getAvatarNameStyle();
            if (style.color.isProvided())
            {
                row["color"] = colorHex(style.color().get());
            }
            LLView* slider = item->findChild<LLView>("volume_slider");
            LLSD volume = LLSD::emptyMap();
            volume["visible"] = slider && slider->getVisible();
            if (LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(slider))
            {
                volume["value"] = ctrl->getValue().asReal();
                volume["enabled"] = ctrl->getEnabled();
            }
            row["volume"] = volume;
            LLView* profile = item->findChild<LLView>("profile_btn");
            row["profile"] = profile && profile->getVisible();
            LLView* indicator = item->findChild<LLView>("speaking_indicator");
            row["indicator"] = indicator && indicator->getVisible();
            rows.append(row);

            const S32 level = levelOf(indicator, id);
            auto known = m.levels.find(id.asString());
            if (known == m.levels.end() || known->second != level)
            {
                m.levels[id.asString()] = level;
                levels[id.asString()] = level;
            }
        }
        uuid_vec_t selected_ids;
        list->getSelectedUUIDs(selected_ids);
        LLSD selected = LLSD::emptyArray();
        for (const LLUUID& id : selected_ids)
        {
            selected.append(id.asString());
        }
        LLSD content = LLSD::emptyMap();
        content["rows"] = rows;
        content["selected"] = selected;
        notation = ll_pretty_print_sd(content);
        if (notation != m.rows)
        {
            m.rows = notation;
            LLSD rows_message = LLSD::emptyMap();
            rows_message["kind"] = "list";
            rows_message["list"] = "speakers_list";
            rows_message["rows"] = rows;
            rows_message["selected"] = selected;
            cf::uimodel::publish(m.channel, rows_message);
        }

        // the agent's own indicator (FSFloaterVoiceControls::initAgentData: setSpeakerId(gAgentID))
        FSFloaterVoiceControls* controls = dynamic_cast<FSFloaterVoiceControls*>(floater);
        LLView* agent_indicator = controls ? controls->getAgentSpeakingIndicator() : nullptr;
        const S32 level = levelOf(agent_indicator, gAgentID);
        auto known = m.levels.find("speaking_indicator");
        if (known == m.levels.end() || known->second != level)
        {
            m.levels["speaking_indicator"] = level;
            levels["speaking_indicator"] = level;
        }
        if (levels.size() > 0)
        {
            message["levels"] = levels;
            any = true;
        }
    }

    void flushOne(Mirrored& m)
    {
        if (!sOwns)
        {
            return;
        }
        // bind() forgets what was published when the instance changes (an incoming call's dialog is destroyed when
        // it's answered); the renderer's window is still open until it's told otherwise
        const bool was_visible = m.visible;
        LLFloater* floater = m.bind();
        m.visible = was_visible;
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
            LLSD open = LLSD::emptyMap();
            open["kind"] = "open";
            cf::uimodel::publish(m.channel, open);
        }

        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = floater->getCurrentTitle();
        if (!m.published || title != m.title)
        {
            m.title = title;
            message["title"] = title;
            any = true;
        }
        LLSD widgets = m.mirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        if (&m == &sControls)
        {
            publishSpeakers(m, floater, message, any);
        }
        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(m.channel, message);
        }
        m.published = true;
    }

    void flush()
    {
        flushOne(sControls);
        flushOne(sVolume);
        flushOne(sIncoming);
        flushOne(sOutgoing);
    }

    void onAction(Mirrored& m, const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            // bind again: everything is published anew
            sControls.forget();
            sVolume.forget();
            sIncoming.forget();
            sOutgoing.forget();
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
        if (action == "close")
        {
            // the window's close button (LLFloater::onClickClose)
            floater->closeFloater();
        }
        else if (action == "hover")
        {
            if (&m == &sVolume)
            {
                LLFloaterVoiceVolumeUtil::rendererHover(in["inside"].asBoolean());
            }
        }
        else if (action == "select")
        {
            // LLFlatListView: a click selects the item (and only it, without a modifier); the list commits on
            // selection change (LLAvatarList: setCommitOnSelectionChange(true))
            LLAvatarList* list = speakersOf(floater);
            if (list)
            {
                list->resetSelection(true);
                for (const LLSD& id : llsd::inArray(in["ids"]))
                {
                    list->selectItemByUUID(id.asUUID());
                }
            }
        }
        else if (action == "double_click")
        {
            if (LLAvatarListItem* item = rowOf(floater, in["row"]))
            {
                item->handleDoubleClick(1, 1, 0);
            }
        }
        else if (action == "row_volume")
        {
            LLAvatarListItem* item = rowOf(floater, in["row"]);
            LLUICtrl* slider = item ? item->findChild<LLUICtrl>("volume_slider") : nullptr;
            if (slider && slider->getVisible() && slider->getEnabled())
            {
                slider->setValue(in["value"].asReal());
                slider->onCommit();
            }
        }
        else if (action == "row_profile")
        {
            LLAvatarListItem* item = rowOf(floater, in["row"]);
            LLUICtrl* button = item ? item->findChild<LLUICtrl>("profile_btn") : nullptr;
            if (button && button->getVisible() && button->getEnabled())
            {
                button->onCommit();
            }
        }
        else if (action == "row_indicator")
        {
            LLAvatarListItem* item = rowOf(floater, in["row"]);
            LLView* indicator = item ? item->findChild<LLView>("speaking_indicator") : nullptr;
            if (indicator && indicator->getVisible())
            {
                indicator->handleMouseUp(0, 0, 0);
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
    sControls.channel = "voice_controls";
    sControls.reg = "fs_voice_controls";
    sVolume.channel = "voice_volume";
    sVolume.reg = "floater_voice_volume";
    cf::uimodel::registerHandler(sControls.channel, [](const LLSD& in) { onAction(sControls, in); });
    cf::uimodel::registerHandler(sVolume.channel, [](const LLSD& in) { onAction(sVolume, in); });
    // the call dialogs (llimview.cpp): an incoming call's LLIncomingCallDialog (one instance per invitation, keyed by
    // its payload: the oldest visible one is mirrored) and the one LLOutgoingCallDialog (key OCD_KEY)
    sIncoming.channel = "incoming_call";
    sIncoming.reg = "incoming_call";
    sIncoming.find = []() -> LLFloater*
    {
        for (LLFloater* f : LLFloaterReg::getFloaterList("incoming_call"))
        {
            if (f && f->getVisible())
            {
                return f;
            }
        }
        return nullptr;
    };
    sOutgoing.channel = "outgoing_call";
    sOutgoing.reg = "outgoing_call";
    sOutgoing.find = []() -> LLFloater*
    {
        return LLFloaterReg::findInstance("outgoing_call", LLOutgoingCallDialog::OCD_KEY);
    };
    cf::uimodel::registerHandler(sIncoming.channel, [](const LLSD& in) { onAction(sIncoming, in); });
    cf::uimodel::registerHandler(sOutgoing.channel, [](const LLSD& in) { onAction(sOutgoing, in); });
    cf::uimodel::registerFlush(&flush);
}

bool rendererOwns()
{
    return sOwns;
}
}
}
