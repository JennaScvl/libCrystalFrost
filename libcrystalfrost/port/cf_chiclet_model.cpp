/*
 * libcrystalfrost - the chiclet bar's model: the channel "chiclets" (port/cf_chiclet_model.h). Firestorm's LLChicletBar,
 * its LLChicletPanel and chiclets and the IM / notification wells stay the logic; the renderer draws them, and its
 * clicks, menu items and scrolling come back here as the llui calls Firestorm makes for the same input (the chiclet's
 * mouse down and its button's release, the chiclets' menu handlers, the panel's scroll callbacks).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewercontrol.h"

#include "cf_chiclet_model.h"

#include "cf_ui_model.h"

#include "fsfloaterim.h"
#include "llavataractions.h"
#include "llbutton.h"
#include "llchiclet.h"
#include "llchicletbar.h"
#include "llfocusmgr.h"
#include "lliconctrl.h"
#include "llsdserialize.h"
#include "lltextbox.h"
#include "lluictrlfactory.h"

#include <sstream>

namespace cf
{
namespace chiclets
{
const std::string CHANNEL = "chiclets";

namespace
{
    std::string sLastState;     // the state as last published (notation)

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    LLChicletBar* chicletBar()
    {
        // LLChicletBar::getInstance() builds the bar: only once LLViewerWindow::initWorldUI has
        return LLChicletBar::instanceExists() ? LLChicletBar::getInstance() : nullptr;
    }

    LLChicletPanel* chicletPanel()
    {
        LLChicletBar* bar = chicletBar();
        return bar ? bar->getChicletPanel() : nullptr;
    }

    // ---- what each chiclet class is ----

    struct ChicletKind
    {
        const char* type;       // the widget template (LLDefaultChildRegistry name)
        const char* icon;       // its icon control's name (the template's icon block)
        const char* menu;       // createPopupMenu's file
        const char* function;   // the menu registrar's commit function
    };

    const ChicletKind* kindOf(LLChiclet* chiclet)
    {
        static const ChicletKind P2P = { "fs_chiclet_im_p2p", "avatar_icon", "menu_fs_imchiclet_p2p.xml", "IMChicletMenu.Action" };
        static const ChicletKind GROUP = { "fs_chiclet_im_group", "group_icon", "menu_fs_imchiclet_group.xml", "IMChicletMenu.Action" };
        static const ChicletKind ADHOC = { "fs_chiclet_im_adhoc", "adhoc_icon", "menu_fs_imchiclet_adhoc.xml", "IMChicletMenu.Action" };
        static const ChicletKind SCRIPT = { "chiclet_script", "chiclet_icon", "menu_script_chiclet.xml", "ScriptChiclet.Action" };
        static const ChicletKind OFFER = { "chiclet_offer", "chiclet_icon", "menu_inv_offer_chiclet.xml", "InvOfferChiclet.Action" };
        if (dynamic_cast<LLIMP2PChiclet*>(chiclet))     return &P2P;
        if (dynamic_cast<LLIMGroupChiclet*>(chiclet))   return &GROUP;
        if (dynamic_cast<LLAdHocChiclet*>(chiclet))     return &ADHOC;
        if (dynamic_cast<LLScriptChiclet*>(chiclet))    return &SCRIPT;
        if (dynamic_cast<LLInvOfferChiclet*>(chiclet))  return &OFFER;
        return nullptr;
    }

    struct WellKind
    {
        const char* name;       // the well's name in panel_chiclet_bar.xml
        const char* menu;       // createMenu's file
        const char* function;   // the menu registrar's commit function
    };

    const WellKind WELLS[] = {
        { "im_well", "menu_fs_im_well_button.xml", "IMWellChicletMenu.Action" },
        { "notification_well", "menu_notification_well_button.xml", "NotificationWellChicletMenu.Action" },
    };

    const WellKind* wellKind(const std::string& name)
    {
        for (const WellKind& well : WELLS)
        {
            if (name == well.name)
            {
                return &well;
            }
        }
        return nullptr;
    }

    LLSysWellChiclet* findWell(const std::string& name)
    {
        LLChicletBar* bar = chicletBar();
        return bar && wellKind(name) ? bar->findChild<LLSysWellChiclet>(name) : nullptr;
    }

    LLIMChiclet* findChiclet(const LLUUID& session_id)
    {
        LLChicletPanel* panel = chicletPanel();
        return panel ? panel->findChiclet<LLIMChiclet>(session_id) : nullptr;
    }

    LLSD colorArray(const LLColor4& c)
    {
        LLSD sd = LLSD::emptyArray();
        sd.append(c.mV[VRED]);
        sd.append(c.mV[VGREEN]);
        sd.append(c.mV[VBLUE]);
        sd.append(c.mV[VALPHA]);
        return sd;
    }

    // ---- the menus' item enabling ----

    bool imWindowOpen(const LLUUID& session_id)
    {
        FSFloaterIM* open_im_floater = FSFloaterIM::findInstance(session_id);
        return open_im_floater && open_im_floater->getVisible();
    }

    // The items the chiclet's updateMenuItems enables (LLIMP2PChiclet::updateMenuItems,
    // LLIMGroupChiclet::updateMenuItems), as they would be if the menu opened now.
    LLSD menuItems(LLIMChiclet* chiclet)
    {
        LLSD items = LLSD::emptyMap();
        if (chiclet->getSessionId().isNull())
        {
            return items;
        }
        if (dynamic_cast<LLIMP2PChiclet*>(chiclet))
        {
            bool open_window_exists = imWindowOpen(chiclet->getSessionId());
            items["Send IM"] = !open_window_exists;

            bool is_friend = LLAvatarActions::isFriend(chiclet->getOtherParticipantId());
            items["Add Friend"] = !is_friend;
        }
        else if (dynamic_cast<LLIMGroupChiclet*>(chiclet))
        {
            bool open_window_exists = imWindowOpen(chiclet->getSessionId());
            items["Chat"] = !open_window_exists;
        }
        return items;
    }

    // ---- state ----

    LLSD chicletState(LLIMChiclet* chiclet, const ChicletKind& kind)
    {
        LLSD state = LLSD::emptyMap();
        state["type"] = kind.type;
        state["session_id"] = chiclet->getSessionId();
        state["other_id"] = chiclet->getOtherParticipantId();

        // the icon control's value: a texture id (LLAvatarIconCtrl / LLChicletGroupIconCtrl set the picture's id) or a
        // skin image name (their default icon)
        std::string icon_id;
        std::string icon_image;
        if (LLIconCtrl* icon = chiclet->findChild<LLIconCtrl>(kind.icon, false))
        {
            const LLSD value = icon->getValue();
            if (value.isUUID())
            {
                if (value.asUUID().notNull())
                {
                    icon_id = value.asUUID().asString();
                }
            }
            else
            {
                icon_image = value.asString();
            }
        }
        state["icon_id"] = icon_id;
        state["icon_image"] = icon_image;
        // LLAdHocChiclet tints its avatar icon (avatar_icon_color); LLIconCtrl's colour is white otherwise
        state["icon_color"] = dynamic_cast<LLAdHocChiclet*>(chiclet)
            ? colorArray(LLUICtrlFactory::getDefaultParams<LLAdHocChiclet>().avatar_icon_color().get())
            : colorArray(LLColor4::white);

        state["tooltip"] = chiclet->getToolTip();
        state["counter"] = chiclet->getCounter();
        LLTextBox* counter = chiclet->findChild<LLTextBox>("unread", false);
        state["counter_text"] = counter ? counter->getText() : std::string();
        state["show_counter"] = chiclet->getShowCounter();
        LLView* new_message_icon = chiclet->findChild<LLView>("new_message_icon", false);
        state["new_messages"] = new_message_icon && new_message_icon->getVisible();
        LLButton* button = chiclet->findChild<LLButton>("chiclet_button", false);
        state["toggled"] = button && button->getToggleState();
        state["show_speaker"] = chiclet->getShowSpeaker();
        state["scrolled_on_add"] = chiclet->getScrolledToOnAdd();

        // LLIMChiclet::canCreateMenu: no menu without a session
        state["menu"] = chiclet->getSessionId().notNull() ? kind.menu : "";
        state["items"] = menuItems(chiclet);
        return state;
    }

    LLSD wellState(LLChicletBar* bar, const WellKind& kind)
    {
        LLSD state = LLSD::emptyMap();
        LLSysWellChiclet* well = bar->findChild<LLSysWellChiclet>(kind.name);
        LLView* panel = bar->findChild<LLView>(std::string(kind.name) + "_panel");
        LLButton* button = well ? well->getButtonForModel() : nullptr;
        state["visible"] = panel && panel->getVisible();
        state["enabled"] = button && button->getEnabled();
        state["toggled"] = button && button->getToggleState();
        state["lit"] = well && well->getNewMessagesState();
        state["flashing"] = well && well->isFlashingForModel();
        state["counter"] = well ? well->getCounter() : 0;
        state["label"] = button ? button->getCurrentLabel().getString() : std::string();
        state["tooltip"] = button ? button->getToolTip() : std::string();
        state["menu"] = kind.menu;
        LLSD enable = LLSD::emptyMap();
        if (well)
        {
            // menu_fs_im_well_button.xml / menu_notification_well_button.xml: "Close All"'s on_enable
            enable["can close all"] = well->isMenuItemEnabledForModel(LLSD("can close all"));
        }
        state["enable"] = enable;
        return state;
    }

    LLSD currentState(LLChicletBar* bar)
    {
        LLSD state = LLSD::emptyMap();
        LLView* container = bar->getParent();
        state["container"] = container ? container->getName() : std::string();
        state["bar_visible"] = container && bar->getVisible() && container->getVisible();

        LLChicletPanel* panel = bar->getChicletPanel();
        state["list_visible"] = panel && panel->getVisible();

        LLSD chiclets = LLSD::emptyArray();
        if (panel)
        {
            for (S32 i = 0; i < panel->getChicletCount(); ++i)
            {
                LLIMChiclet* chiclet = panel->getChiclet<LLIMChiclet>(i);
                const ChicletKind* kind = chiclet ? kindOf(chiclet) : nullptr;
                if (kind)
                {
                    chiclets.append(chicletState(chiclet, *kind));
                }
            }
        }
        state["chiclets"] = chiclets;

        LLSD wells = LLSD::emptyMap();
        for (const WellKind& kind : WELLS)
        {
            wells[kind.name] = wellState(bar, kind);
        }
        state["wells"] = wells;
        return state;
    }

    void flush()
    {
        LLChicletBar* bar = chicletBar();
        if (!bar || !bar->getParent())
        {
            return;     // before LLViewerWindow::initWorldUI placed the bar
        }
        LLSD state = currentState(bar);
        std::string text = notation(state);
        if (text == sLastState)
        {
            return;
        }
        sLastState = std::move(text);
        state["kind"] = "state";
        cf::uimodel::publish(CHANNEL, state);
    }

    // ---- actions ----

    // llui's click on a chiclet / well (LLViewerWindow -> the chiclet's handleMouseDown, or handleDoubleClick for the
    // second click of a double click, at its button's centre; then the release on the button, which holds the mouse
    // capture its mouse down took): LLChiclet::handleMouseDown's commit, the button's commit and click callbacks.
    void clickChiclet(LLChiclet* chiclet, LLButton* button, bool double_click)
    {
        if (!chiclet || !button || !chiclet->isInVisibleChain())
        {
            return;
        }
        const LLRect rect = button->getRect();
        const S32 x = rect.getCenterX();
        const S32 y = rect.getCenterY();
        LLView* view = chiclet;     // LLChiclet's handleMouseDown is protected; LLView's is the entry llui uses
        if (double_click)
        {
            view->handleDoubleClick(x, y, MASK_NONE);
        }
        else
        {
            view->handleMouseDown(x, y, MASK_NONE);
        }
        if (gFocusMgr.getMouseCapture() == button)
        {
            const LLRect local = button->getLocalRect();
            button->handleMouseUp(local.getCenterX(), local.getCenterY(), MASK_NONE);
        }
    }

    void onClick(const LLSD& in)
    {
        const bool double_click = in["double"].asBoolean();
        if (in.has("well"))
        {
            LLSysWellChiclet* well = findWell(in["well"].asString());
            clickChiclet(well, well ? well->getButtonForModel() : nullptr, double_click);
            return;
        }
        LLIMChiclet* chiclet = findChiclet(in["session_id"].asUUID());
        clickChiclet(chiclet, chiclet ? chiclet->findChild<LLButton>("chiclet_button", false) : nullptr, double_click);
    }

    // An item of the chiclet's / well's context menu: the handler its menu's registrar binds to the function, as the
    // menu item's commit runs it (only for an enabled item).
    void onMenu(const LLSD& in)
    {
        const std::string function = in["function"].asString();
        const LLSD parameter = LLSD(in["parameter"].asString());
        if (in.has("well"))
        {
            const WellKind* kind = wellKind(in["well"].asString());
            LLSysWellChiclet* well = findWell(in["well"].asString());
            if (!kind || !well || function != kind->function)
            {
                return;
            }
            // "Close All"'s on_enable (IMWellChicletMenu.EnableItem / NotificationWellChicletMenu.EnableItem)
            if (parameter.asString() == "close all" && !well->isMenuItemEnabledForModel(LLSD("can close all")))
            {
                return;
            }
            well->runMenuItemForModel(parameter);
            return;
        }

        LLIMChiclet* chiclet = findChiclet(in["session_id"].asUUID());
        const ChicletKind* kind = chiclet ? kindOf(chiclet) : nullptr;
        // LLIMChiclet::canCreateMenu: no menu without a session
        if (!kind || function != kind->function || chiclet->getSessionId().isNull())
        {
            return;
        }
        const LLSD items = menuItems(chiclet);
        const std::string item = in["item"].asString();
        if (items.has(item) && !items[item].asBoolean())
        {
            return;
        }
        chiclet->runMenuItemForModel(parameter);
    }

    void onScroll(const LLSD& in)
    {
        if (LLChicletPanel* panel = chicletPanel())
        {
            panel->scrollForModel(in["what"].asString(), in["clicks"].asInteger());
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "click")          onClick(in);
        else if (action == "menu")      onMenu(in);
        else if (action == "scroll")    onScroll(in);
        else
        {
            LL_WARNS("UIModel") << "chiclets: unknown action " << action << LL_ENDL;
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

void reset()
{
    sLastState.clear();
}
}
}
