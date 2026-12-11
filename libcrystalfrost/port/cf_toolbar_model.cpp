/*
 * libcrystalfrost - the toolbars' model: the channel "toolbars" (port/cf_toolbar_model.h). Firestorm's LLToolBarView and
 * its LLToolBars stay the logic; the renderer draws them and its presses, menus and drops come back here as the
 * llui calls Firestorm makes for the same input (LLToolBarButton's mouse down / up, LLToolBar's context menu
 * handlers, LLToolBarView::handleDragTool / handleDropTool, LLFloaterToybox's buttons, LLPanelStandStopFlying's).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_toolbar_model.h"

#include "cf_ui_model.h"

#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcommandmanager.h"
#include "lleventtimer.h"
#include "llflashtimer.h"
#include "llfocusmgr.h"
#include "lllayoutstack.h"
#include "llmoveview.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llsdserialize.h"
#include "lltoolbar.h"
#include "lltoolbarview.h"
#include "lltrans.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

#include <list>
#include <sstream>

namespace cf
{
namespace toolbars
{
const std::string CHANNEL = "toolbars";

namespace
{
    // The drag source "toybox" (LLFloaterToybox's read-only toolbar).
    constexpr S32 LOCATION_TOYBOX = -1;

    bool sOwnsToolbars = false;
    bool sOwnsChiclets = false;

    std::string sLastState;         // the state's changing part as last published (notation)
    LLSD        sCommandInfo;       // {name: {label, tooltip, icon, toybox}}: fixed once the commands are loaded
    LLSD        sToyboxOrder;       // LLFloaterToybox::postBuild's order
    U32         sCommandInfoCount = 0;

    LLHandle<LLView> sPressed;      // the toolbar button a renderer "down" pressed (its "up" releases it)
    LLHandle<LLPanel> sStandFly;    // LLPanelStandStopFlying, once LLViewerWindow::initWorldUI has put it in place

    bool        sDragging = false;  // between "drag_start" and "drop" / "drag_end"
    std::string sDragCommand;
    S32         sDragFrom = LLToolBarEnums::TOOLBAR_NONE;

    // LLButton's images and LLEventTimer's period are protected: read through a derived class's member pointer
    // (neither class is ever instantiated).
    struct ButtonAccess : public LLButton
    {
        static LLPointer<LLUIImage> LLButton::* unselectedImage() { return &ButtonAccess::mImageUnselected; }
        static LLPointer<LLUIImage> LLButton::* disabledImage() { return &ButtonAccess::mImageDisabled; }
    };

    struct TimerAccess : public LLEventTimer
    {
        static F32 LLEventTimer::* period() { return &TimerAccess::mPeriod; }
    };

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    void publishKind(const char* kind, LLSD message = LLSD::emptyMap())
    {
        message["kind"] = kind;
        cf::uimodel::publish(CHANNEL, message);
    }

    const char* locationName(S32 location)
    {
        switch (location)
        {
        case LLToolBarEnums::TOOLBAR_LEFT:      return "left";
        case LLToolBarEnums::TOOLBAR_RIGHT:     return "right";
        case LLToolBarEnums::TOOLBAR_BOTTOM:    return "bottom";
        case LOCATION_TOYBOX:                   return "toybox";
        default:                                return "";
        }
    }

    S32 locationFromName(const std::string& name)
    {
        if (name == "left")     return LLToolBarEnums::TOOLBAR_LEFT;
        if (name == "right")    return LLToolBarEnums::TOOLBAR_RIGHT;
        if (name == "bottom")   return LLToolBarEnums::TOOLBAR_BOTTOM;
        if (name == "toybox")   return LOCATION_TOYBOX;
        return LLToolBarEnums::TOOLBAR_NONE;
    }

    LLToolBar* toolbarAt(S32 location)
    {
        if (!gToolBarView || location < LLToolBarEnums::TOOLBAR_FIRST || location > LLToolBarEnums::TOOLBAR_LAST)
        {
            return nullptr;
        }
        return gToolBarView->getToolbar((LLToolBarEnums::EToolBarLocation)location);
    }

    LLToolBarButton* buttonIn(LLToolBar* toolbar, const std::string& command)
    {
        return toolbar && !command.empty() ? toolbar->findChild<LLToolBarButton>(command) : nullptr;
    }

    bool toolbarsLocked()
    {
        return gSavedSettings.getBOOL("LockToolbars");
    }

    // ---- state ----

    const char* buttonTypeName(LLToolBarEnums::ButtonType type)
    {
        switch (type)
        {
        case LLToolBarEnums::BTNTYPE_ICONS_ONLY:    return "icons_only";
        case LLToolBarEnums::BTNTYPE_TEXT_ONLY:     return "text_only";
        default:                                    return "icons_with_text";
        }
    }

    const char* alignmentName(LLToolBarEnums::Alignment alignment)
    {
        switch (alignment)
        {
        case LLToolBarEnums::ALIGN_START:   return "left";
        case LLToolBarEnums::ALIGN_END:     return "right";
        default:                            return "center";
        }
    }

    const char* layoutStyleName(LLToolBarEnums::LayoutStyle style)
    {
        switch (style)
        {
        case LLToolBarEnums::LAYOUT_STYLE_EQUALIZE: return "equalize";
        case LLToolBarEnums::LAYOUT_STYLE_FILL:     return "fill";
        default:                                    return "none";
        }
    }

    LLSD rectArray(const LLRect& rect)
    {
        LLSD sd = LLSD::emptyArray();
        sd.append(rect.mLeft);
        sd.append(rect.mBottom);
        sd.append(rect.getWidth());
        sd.append(rect.getHeight());
        return sd;
    }

    // LLButton's flash timer gets its count from the toolbar's button params (widgets/toolbar.xml,
    // toolbar_vertical.xml: button_flash_count), else from FlashCount (LLFlashTimer's constructor).
    S32 flashCount(LLToolBar* toolbar)
    {
        const LLToolBar::Params& params = dynamic_cast<LLToolBarVertical*>(toolbar)
            ? (const LLToolBar::Params&)LLUICtrlFactory::getDefaultParams<LLToolBarVertical>()
            : LLUICtrlFactory::getDefaultParams<LLToolBar>();
        const LLToolBarButton::Params* button = &params.button_icon_and_text();
        switch (toolbar->getButtonType())
        {
        case LLToolBarEnums::BTNTYPE_ICONS_ONLY:    button = &params.button_icon();   break;
        case LLToolBarEnums::BTNTYPE_TEXT_ONLY:     button = &params.button();        break;
        default:                                    break;
        }
        if (button->button_flash_count.isProvided() && button->button_flash_count() > 0)
        {
            return button->button_flash_count();
        }
        return gSavedSettings.getS32("FlashCount");
    }

    LLSD buttonState(LLToolBar* toolbar, LLToolBarButton* button, LLCommand* command)
    {
        LLSD state = LLSD::emptyMap();
        // LLToolBarButton::setEnabled() swaps the images to the disabled ones (it leaves LLView enabled, FIRE-5552)
        LLUIImage* disabled = (button->*ButtonAccess::disabledImage()).get();
        state["enabled"] = (button->*ButtonAccess::unselectedImage()).get() != disabled || !disabled;
        state["running"] = button->getToggleState();
        LLFlashTimer* timer = button->getFlashTimer();
        state["flashing"] = timer && timer->isFlashingInProgress();
        state["flash"] = button->getFlashing();
        state["flash_rate"] = timer ? (F64)(timer->*TimerAccess::period()) : 0.0;
        state["flash_count"] = timer ? flashCount(toolbar) : 0;
        // LLToolBar::createButton(): checkbox_control and the stop function only on editable toolbars
        if (!toolbar->isReadOnly() && !command->checkboxControlVariableName().empty())
        {
            const std::string& setting = command->checkboxControlVariableName();
            LLControlVariable* control = LLUI::getInstance()->getControlControlGroup(setting).getControl(setting);
            LLSD checkbox = LLSD::emptyMap();
            checkbox["setting"] = setting;
            checkbox["value"] = control ? control->getValue().asBoolean() : false;
            state["checkbox"] = checkbox;
        }
        state["held"] = !toolbar->isReadOnly() && !command->executeStopFunctionName().empty();
        return state;
    }

    LLPanelStandStopFlying* standFlyPanel()
    {
        // LLPanelStandStopFlying::getInstance() builds the panel on its first call (LLViewerWindow::initWorldUI's):
        // it is looked for in its container until then.
        if (!sStandFly.get() && gToolBarView)
        {
            if (LLPanel* container = gToolBarView->findChild<LLPanel>("state_management_buttons_container"))
            {
                if (LLPanelStandStopFlying* panel = container->findChild<LLPanelStandStopFlying>("panel_stand_stop_flying", false))
                {
                    sStandFly = panel->getHandle();
                }
            }
        }
        return dynamic_cast<LLPanelStandStopFlying*>(sStandFly.get());
    }

    LLSD standFlyState()
    {
        LLSD state = LLSD::emptyMap();
        LLPanelStandStopFlying* panel = standFlyPanel();
        state["visible"] = panel && panel->getVisible();
        // LLPanelStandStopFlying::reparent(): in the movement controls (mAttached) or in its original container
        state["attached"] = panel && panel->getParent()
                            && panel->getParent()->getName() == "state_management_buttons_container";
        LLSD buttons = LLSD::emptyMap();
        for (const char* name : { "stand_btn", "stop_fly_btn", "flycam_btn" })
        {
            LLButton* button = panel ? panel->findChild<LLButton>(name) : nullptr;
            LLSD info = LLSD::emptyMap();
            info["visible"] = button && button->getVisible();
            info["enabled"] = button && button->getEnabled();
            info["label"] = button ? button->getLabelUnselected() : std::string();
            info["tooltip"] = button ? button->getToolTip() : std::string();
            buttons[name] = info;
        }
        state["buttons"] = buttons;
        return state;
    }

    // The state's changing part: everything but the commands' fixed info and the toybox's order.
    LLSD changingState()
    {
        LLSD state = LLSD::emptyMap();
        LLView* holder = gToolBarView->getParent();
        state["holder"] = rectArray(holder ? holder->calcScreenRect() : gToolBarView->calcScreenRect());
        state["show_toolbars"] = gToolBarView->getToolBarsVisible();
        state["hide_bottom_on_empty"] = gToolBarView->getHideBottomOnEmpty();
        state["locked"] = toolbarsLocked();

        LLCommandManager& mgr = LLCommandManager::instance();
        LLSD toolbars = LLSD::emptyMap();
        LLSD buttons = LLSD::emptyMap();
        for (S32 loc = LLToolBarEnums::TOOLBAR_FIRST; loc <= LLToolBarEnums::TOOLBAR_LAST; ++loc)
        {
            LLToolBar* toolbar = toolbarAt(loc);
            if (!toolbar)
            {
                continue;
            }
            LLSD commands = LLSD::emptyArray();
            for (const LLCommandId& id : toolbar->getCommandsList())
            {
                LLCommand* command = mgr.getCommand(id);
                if (!command)
                {
                    continue;
                }
                commands.append(command->name());
                if (LLToolBarButton* button = buttonIn(toolbar, command->name()))
                {
                    buttons[command->name()] = buttonState(toolbar, button, command);
                }
            }
            LLSD info = LLSD::emptyMap();
            info["commands"] = commands;
            info["button_type"] = buttonTypeName(toolbar->getButtonType());
            info["alignment"] = alignmentName(toolbar->getAlignment());
            info["layout_style"] = layoutStyleName(toolbar->getLayoutStyle());
            info["read_only"] = toolbar->isReadOnly();
            toolbars[locationName(loc)] = info;
        }
        state["toolbars"] = toolbars;
        state["buttons"] = buttons;
        state["stand_fly"] = standFlyState();

        // LLLayoutStack <FS:Zi> save_sizes: the chat bar / toolbar stack (panel_toolbar_view.xml)
        LLSD saved = LLSD::emptyMap();
        static const std::string SAVED_SIZES = "layout_size_chat_bar_stack";
        if (gSavedPerAccountSettings.controlExists(SAVED_SIZES))
        {
            const LLSD sizes = gSavedPerAccountSettings.getLLSD(SAVED_SIZES);
            saved[SAVED_SIZES] = sizes.isArray() ? sizes : LLSD::emptyArray();
        }
        state["saved_sizes"] = saved;
        state["ui_resize_bar_height"] = gSavedSettings.getS32("UIResizeBarHeight");
        return state;
    }

    bool compare_localized_command_labels(LLCommand* cmd1, LLCommand* cmd2)
    {
        std::string lab1 = LLTrans::getString(cmd1->labelRef());
        std::string lab2 = LLTrans::getString(cmd2->labelRef());

        return (lab1 < lab2);
    }

    // The commands' fixed info and LLFloaterToybox::postBuild's order, built again if the command count changes.
    void updateCommandInfo()
    {
        LLCommandManager& cmdMgr = LLCommandManager::instance();
        if (sCommandInfoCount == cmdMgr.commandCount() && sCommandInfo.isMap())
        {
            return;
        }
        sCommandInfoCount = cmdMgr.commandCount();
        sCommandInfo = LLSD::emptyMap();

        //
        // Sort commands by localized labels so they will appear alphabetized in all languages
        //

        std::list<LLCommand *> alphabetized_commands;

        for (U32 i = 0; i < cmdMgr.commandCount(); i++)
        {
            LLCommand * command = cmdMgr.getCommand(i);

            if (command->availableInToybox())
            {
                alphabetized_commands.push_back(command);
            }

            LLSD info = LLSD::emptyMap();
            info["label"] = LLTrans::getString(command->labelRef());
            info["tooltip"] = LLTrans::getString(command->tooltipRef());
            info["icon"] = command->icon();
            info["toybox"] = command->availableInToybox();
            sCommandInfo[command->name()] = info;
        }

        alphabetized_commands.sort(compare_localized_command_labels);

        sToyboxOrder = LLSD::emptyArray();
        for (LLCommand* command : alphabetized_commands)
        {
            sToyboxOrder.append(command->name());
        }
    }

    void flush()
    {
        if (!gToolBarView)
        {
            return;
        }
        LLSD state = changingState();
        std::string text = notation(state);
        if (text == sLastState)
        {
            return;
        }
        sLastState = std::move(text);

        // commands: every command in a toolbar or in the toybox, with its toolbar (LLToolBarView::hasCommand)
        updateCommandInfo();
        LLSD commands = LLSD::emptyMap();
        LLCommandManager& mgr = LLCommandManager::instance();
        for (LLSD::map_const_iterator it = sCommandInfo.beginMap(); it != sCommandInfo.endMap(); ++it)
        {
            LLCommand* command = mgr.getCommand(it->first);
            const S32 location = command ? gToolBarView->hasCommand(command->id()) : LLToolBarEnums::TOOLBAR_NONE;
            if (!it->second["toybox"].asBoolean() && location == LLToolBarEnums::TOOLBAR_NONE)
            {
                continue;
            }
            LLSD info = it->second;
            info["location"] = locationName(location);
            commands[it->first] = info;
        }
        state["commands"] = commands;

        // LLFloaterToybox: its buttons, and the suffix onToolBarButtonEnter adds to their tooltips
        LLSD toybox = LLSD::emptyMap();
        toybox["commands"] = sToyboxOrder;
        LLSD suffix = LLSD::emptyMap();
        suffix["bottom"] = LLTrans::getString("Toolbar_Bottom_Tooltip");
        suffix["left"] = LLTrans::getString("Toolbar_Left_Tooltip");
        suffix["right"] = LLTrans::getString("Toolbar_Right_Tooltip");
        toybox["suffix"] = suffix;
        state["toybox"] = toybox;

        publishKind("state", state);
    }

    // ---- actions ----

    void endDrag()
    {
        // LLToolBarView::resetDragTool(NULL)
        sDragging = false;
        sDragCommand.clear();
        sDragFrom = LLToolBarEnums::TOOLBAR_NONE;
        if (gToolBarView)
        {
            LLToolBarView::resetDragTool(nullptr);
        }
    }

    // A point of the button that none of its visible children covers: its centre if free, else the nearest free
    // column on its centre line (then any free row)
    void pressPoint(LLView* button, S32& x, S32& y)
    {
        const LLRect rect = button->getLocalRect();
        const auto free = [button](S32 px, S32 py)
        {
            for (LLView* child : *button->getChildList())
            {
                if (child->getVisible() && child->getRect().pointInRect(px, py))
                {
                    return false;
                }
            }
            return true;
        };
        const S32 cx = rect.getCenterX();
        const S32 cy = rect.getCenterY();
        for (S32 d = 0; d <= rect.getWidth(); ++d)
        {
            for (S32 px : { cx - d, cx + d })
            {
                if (px >= rect.mLeft && px < rect.mRight && free(px, cy))
                {
                    x = px;
                    y = cy;
                    return;
                }
            }
        }
        for (S32 py = rect.mBottom; py < rect.mTop; ++py)
        {
            for (S32 px = rect.mLeft; px < rect.mRight; ++px)
            {
                if (free(px, py))
                {
                    x = px;
                    y = py;
                    return;
                }
            }
        }
        x = cx;
        y = cy;
    }

    // llui's mouse down / up on a toolbar button (at a point of its own, pressPoint) (LLViewerWindow -> LLToolBarButton::handleMouseDown /
    // LLButton::handleMouseUp): the click sounds, the mouse down / up callbacks of commands with a stop function, the
    // toggle of control_variable buttons, the commit (LLToolBarButton::callIfEnabled).
    void onButton(const LLSD& in)
    {
        LLToolBarButton* button = buttonIn(toolbarAt(locationFromName(in["location"].asString())), in["command"].asString());
        if (!button)
        {
            return;
        }
        // the press lands on the button itself, not on a child that takes the mouse first (LLButton::handleMouseDown
        // asks its children first): the speak button's FS checkbox (checkbox_control "PushToTalkToggle") may sit at
        // its centre, and a press there would toggle the setting instead of pressing the button
        S32 x = 0;
        S32 y = 0;
        pressPoint(button, x, y);
        const std::string what = in["what"].asString();
        if (what == "down")
        {
            // a press the renderer never released: llui would have released it outside the button first
            if (LLView* pressed = sPressed.get())
            {
                sPressed = LLHandle<LLView>();
                gFocusMgr.setMouseCapture(pressed);
                pressed->handleMouseUp(-1, -1, MASK_NONE);
            }
            button->handleMouseDown(x, y, MASK_NONE);
            // libcrystalfrost: the capture is given back for the release only; meanwhile the raw mouse moves would reach
            // LLToolBarButton::handleHover and start llui's own drag (the renderer runs the drag: "drag_start")
            if (gFocusMgr.getMouseCapture() == button)
            {
                gFocusMgr.setMouseCapture(nullptr);
                sPressed = button->getHandle();
            }
        }
        else if (what == "up" || what == "cancel")
        {
            // LLButton::handleMouseUp handles the release only with the capture its mouse down took
            if (sPressed.get() != button)
            {
                return;
            }
            sPressed = LLHandle<LLView>();
            gFocusMgr.setMouseCapture(button);
            if (what == "up")
            {
                button->handleMouseUp(x, y, MASK_NONE);
            }
            else
            {
                button->handleMouseUp(-1, -1, MASK_NONE);     // outside: the mouse up callback, no toggle, no commit
            }
        }
    }

    // The button's FS checkbox (LLButton's checkbox_control panel, panel_button_checkbox.xml): a click on the
    // checkbox's button when its value differs (llui's mouse down / up on it: its toggle sets the control the
    // checkbox is bound to, then LLCheckBoxCtrl::onCommit).
    void onCheckbox(const LLSD& in)
    {
        if (!gToolBarView)
        {
            return;
        }
        const std::string name = in["command"].asString();
        LLToolBarButton* button = buttonIn(toolbarAt(gToolBarView->hasCommand(LLCommandId(name))), name);
        LLCheckBoxCtrl* check = button ? button->findChild<LLCheckBoxCtrl>("check_control") : nullptr;
        if (!check || !check->isInEnabledChain() || check->get() == in["value"].asBoolean())
        {
            return;
        }
        LLButton* check_button = nullptr;
        for (LLView* child : *check->getChildList())
        {
            if ((check_button = dynamic_cast<LLButton*>(child)))
            {
                break;
            }
        }
        if (!check_button)
        {
            return;
        }
        const LLRect rect = check_button->getLocalRect();
        check_button->handleMouseDown(rect.getCenterX(), rect.getCenterY(), MASK_NONE);
        if (gFocusMgr.getMouseCapture() == check_button)
        {
            check_button->handleMouseUp(rect.getCenterX(), rect.getCenterY(), MASK_NONE);
        }
    }

    // menu_toolbars_horizontal.xml / menu_toolbars_vertical.xml: LLToolBar::createContextMenu's handlers
    void onMenu(const LLSD& in)
    {
        const std::string function = in["function"].asString();
        const std::string param = in["parameter"].asString();
        if (function == "Floater.Show")
        {
            // "Toolbar buttons..." (Floater.Show toybox)
            if (isRendererWindow(param))
            {
                showWindow(param);
            }
            return;
        }
        if (function == "ToggleControl")
        {
            // "Locked" (ToggleControl LockToolbars)
            if (param == "LockToolbars")
            {
                gSavedSettings.setBOOL(param, !gSavedSettings.getBOOL(param));
            }
            return;
        }

        LLToolBar* toolbar = toolbarAt(locationFromName(in["location"].asString()));
        // LLToolBar::handleRightMouseDown: no context menu on a read-only toolbar
        if (!toolbar || toolbar->isReadOnly())
        {
            return;
        }
        if (function == "Toolbars.EnableSetting")
        {
            // LLToolBar::onSettingEnable
            if (param == "icons_with_text")
            {
                toolbar->setButtonType(LLToolBarEnums::BTNTYPE_ICONS_WITH_TEXT);
            }
            else if (param == "icons_only")
            {
                toolbar->setButtonType(LLToolBarEnums::BTNTYPE_ICONS_ONLY);
            }
            // <FS:Zi> Add text only buttons
            else if (param == "text_only")
            {
                toolbar->setButtonType(LLToolBarEnums::BTNTYPE_TEXT_ONLY);
            }
            // </FS:Zi>
        }
        else if (function == "Toolbars.RemoveSelectedCommand")
        {
            // LLToolBar::onRemoveSelectedCommand (mRightMouseTargetButton: the button right-clicked, if any); the item
            // is hidden while LockToolbars (invisibility_control)
            const std::string command = in["command"].asString();
            if (!command.empty() && !toolbarsLocked() && toolbar->hasCommand(LLCommandId(command)))
            {
                toolbar->removeCommand(LLCommandId(command));
            }
        }
        else if (function == "Toolbars.SetAlignment")
        {
            // LLToolBar::onAlignmentChanged
            if (param == "center")
            {
                toolbar->setAlignment(LLToolBarEnums::ALIGN_CENTER);
            }
            else if (param == "left" || param == "top")
            {
                toolbar->setAlignment(LLToolBarEnums::ALIGN_START);
            }
            else if (param == "right" || param == "bottom")
            {
                toolbar->setAlignment(LLToolBarEnums::ALIGN_END);
            }
        }
        else if (function == "Toolbars.SetLayoutStyle")
        {
            // LLToolBar::onLayoutStyleChanged (registered for horizontal toolbars only)
            if (LLToolBarEnums::getOrientation(toolbar->getSideType()) != LLLayoutStack::HORIZONTAL)
            {
                return;
            }
            if (param == "none")
            {
                toolbar->setLayoutStyle(LLToolBarEnums::LAYOUT_STYLE_NONE);
            }
            else if (param == "equalize")
            {
                toolbar->setLayoutStyle(LLToolBarEnums::LAYOUT_STYLE_EQUALIZE);
            }
            else if (param == "fill")
            {
                toolbar->setLayoutStyle(LLToolBarEnums::LAYOUT_STYLE_FILL);
            }
        }
    }

    // LLToolBarView::startDragTool / handleDragTool once past the drag threshold: the command stops if it is in
    // progress and requires stopping. CF-CUT(UI): LLToolDragAndDrop::beginMultiDrag (the renderer runs the drag).
    void onDragStart(const LLSD& in)
    {
        // <FS:Zi> Do not drag and drop when toolbars are locked
        if (!gToolBarView || toolbarsLocked())
        {
            return;
        }
        const std::string name = in["command"].asString();
        LLCommandId command_id(name);
        if (!LLCommandManager::instance().getCommand(command_id))
        {
            return;
        }
        endDrag();
        sDragging = true;
        sDragCommand = name;
        sDragFrom = in.has("location") ? locationFromName(in["location"].asString())
                                       : gToolBarView->hasCommand(command_id);

        // Second, stop the command if it is in progress and requires stopping!
        gToolBarView->stopCommandInProgress(command_id);
    }

    // LLToolBarView::handleDropTool, the rank given (LLToolBar::getRankFromPosition)
    void onDrop(const LLSD& in)
    {
        if (!gToolBarView)
        {
            return;
        }
        // <FS:Zi> Do not drag and drop when toolbars are locked
        if (toolbarsLocked())
        {
            return;
        }

        const std::string name = in["command"].asString();
        const S32 target_loc = locationFromName(in["location"].asString());
        LLToolBar* toolbar = toolbarAt(target_loc);
        if (!toolbar && target_loc != LOCATION_TOYBOX)
        {
            endDrag();
            return;
        }
        // the toybox's toolbar is read-only (floater_toybox.xml)
        const bool target_read_only = toolbar ? toolbar->isReadOnly() : true;

        // Get the command from its uuid
        LLCommandManager& mgr = LLCommandManager::instance();
        LLCommandId command_id(name);
        LLCommand* command = mgr.getCommand(command_id);
        if (command)
        {
            // Suppress the command from the toolbars (including the one it's dropped in,
            // this will handle move position).
            S32 old_toolbar_loc = gToolBarView->hasCommand(command_id);

            if (old_toolbar_loc != LLToolBarEnums::TOOLBAR_NONE)
            {
                // the dragged button's toolbar (mDragToolbarButton->getParentByType<LLToolBar>())
                const S32 from = sDragging && sDragCommand == name ? sDragFrom : old_toolbar_loc;
                LLToolBar* old_toolbar = toolbarAt(from);
                const bool old_read_only = old_toolbar ? old_toolbar->isReadOnly() : (from == LOCATION_TOYBOX);
                if (old_read_only && target_read_only)
                {
                    // do nothing
                }
                else
                {
                    int old_rank = LLToolBar::RANK_NONE;
                    gToolBarView->removeCommand(command_id, old_rank);
                }
            }

            // Convert the (x,y) position in rank in toolbar
            if (!target_read_only)
            {
                int new_rank = in.has("rank") ? in["rank"].asInteger() : LLToolBar::RANK_NONE;
                if (new_rank < 0)
                {
                    new_rank = LLToolBar::RANK_NONE;
                }
                toolbar->addCommand(command_id, new_rank);
            }

            // Save the new toolbars configuration
            gToolBarView->saveToolbarsForModel();
        }
        else
        {
            LL_WARNS() << "Command couldn't be found in command manager" << LL_ENDL;
        }

        endDrag();
    }

    // LLFloaterToybox: its buttons and their confirmations
    bool finish_restore_toybox(const LLSD& notification, const LLSD& response)
    {
        S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

        if (option == 0)
        {
            LLToolBarView::loadDefaultToolbars();
        }

        return false;
    }

    bool finish_clear_all_toybox(const LLSD& notification, const LLSD& response)
    {
        S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

        if (option == 0)
        {
            LLToolBarView::clearAllToolbars();
        }

        return false;
    }

    // libcrystalfrost: llfloatertoybox.cpp is not compiled (the toybox is the renderer's); its registrations are here
    static LLNotificationFunctorRegistration finish_restore_toybox_reg("ConfirmRestoreToybox", finish_restore_toybox);
    static LLNotificationFunctorRegistration finish_clear_all_toybox_reg("ConfirmClearAllToybox", finish_clear_all_toybox);

    void onToybox(const LLSD& in)
    {
        const std::string what = in["what"].asString();
        if (what == "restore_defaults")
        {
            // LLFloaterToybox::onBtnRestoreDefaults
            LLNotificationsUtil::add("ConfirmRestoreToybox");
        }
        else if (what == "clear_all")
        {
            // LLFloaterToybox::onBtnClearAll
            LLNotificationsUtil::add("ConfirmClearAllToybox");
        }
    }

    // A click on LLPanelStandStopFlying's button, as llui's mouse down / up on it.
    void onStandFly(const LLSD& in)
    {
        LLPanelStandStopFlying* panel = standFlyPanel();
        if (!panel || !panel->isInVisibleChain())
        {
            return;
        }
        LLButton* button = panel->findChild<LLButton>(in["button"].asString());
        if (!button || !button->getVisible() || !button->getEnabled())
        {
            return;
        }
        const LLRect rect = button->getLocalRect();
        button->handleMouseDown(rect.getCenterX(), rect.getCenterY(), MASK_NONE);
        if (gFocusMgr.getMouseCapture() == button)
        {
            button->handleMouseUp(rect.getCenterX(), rect.getCenterY(), MASK_NONE);
        }
    }

    // LLLayoutStack <FS:Zi> save_sizes: the account setting, and llui's stack takes the sizes too
    // (LLLayoutStack::refreshFromSettings, as llstartup.cpp applies them)
    void onSavedSizes(const LLSD& in)
    {
        const std::string name = in["name"].asString();
        static const std::string PREFIX = "layout_size_";
        if (name.compare(0, PREFIX.size(), PREFIX) != 0 || !gSavedPerAccountSettings.controlExists(name)
            || !in["sizes"].isArray())
        {
            return;
        }
        gSavedPerAccountSettings.setLLSD(name, in["sizes"]);
        if (gToolBarView)
        {
            if (LLLayoutStack* stack = gToolBarView->findChild<LLLayoutStack>(name.substr(PREFIX.size())))
            {
                stack->refreshFromSettings();
            }
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwnsToolbars = in["toolbars"].asBoolean();
            sOwnsChiclets = in["chiclets"].asBoolean();
            sLastState.clear();
        }
        else if (action == "button")        onButton(in);
        else if (action == "checkbox")      onCheckbox(in);
        else if (action == "menu")          onMenu(in);
        else if (action == "drag_start")    onDragStart(in);
        else if (action == "drop")          onDrop(in);
        else if (action == "drag_end")      endDrag();
        else if (action == "toybox")        onToybox(in);
        else if (action == "stand_fly")     onStandFly(in);
        else if (action == "saved_sizes")   onSavedSizes(in);
        else
        {
            LL_WARNS("UIModel") << "toolbars: unknown action " << action << LL_ENDL;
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

bool rendererOwnsToolbars()
{
    return sOwnsToolbars;
}

bool rendererOwnsChiclets()
{
    return sOwnsChiclets;
}

bool isRendererWindow(const std::string& floater_name)
{
    return floater_name == "toybox";
}

void showWindow(const std::string& floater_name)
{
    if (isRendererWindow(floater_name))
    {
        publishKind("open_toybox");
    }
}

void reset()
{
    // Firestorm saves the toolbars at quit (~LLToolBarView); the library outlives the session
    if (gToolBarView)
    {
        gToolBarView->saveToolbarsForModel();
    }
    sPressed = LLHandle<LLView>();
    endDrag();
    sLastState.clear();
}
}
}
