/**
 * libcrystalfrost: preference controls that do nothing here are drawn red (see cf_prefs_unwired.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_chat_model.h"  // libcrystalfrost: the chat windows are the renderer's

#include "cf_prefs_unwired.h"

#include "cf_menu_unported.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcolorswatch.h"
#include "llcombobox.h"
#include "llcontrol.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "lllineeditor.h"
#include "llmultisliderctrl.h"
#include "llpanel.h"
#include "llradiogroup.h"
#include "llsliderctrl.h"
#include "llspinctrl.h"
#include "lltabcontainer.h"
#include "lltextbox.h"
#include "lluictrlfactory.h"
#include "llxmlnode.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cf { namespace prefs {

namespace
{
    // Generated (tools/menu_port/prefs_wired.py).
    const std::set<std::string> kWiredSettings = {
#define CF_PREFS_WIRED_SETTINGS
#include "cf_prefs_wired.inc"
#undef CF_PREFS_WIRED_SETTINGS
    };
    const std::set<std::string> kRedCallbacks = {
#define CF_PREFS_RED_CALLBACKS
#include "cf_prefs_wired.inc"
#undef CF_PREFS_RED_CALLBACKS
    };
    const std::set<std::string> kWiringCallbacks = {
#define CF_PREFS_WIRING_CALLBACKS
#include "cf_prefs_wired.inc"
#undef CF_PREFS_WIRING_CALLBACKS
    };
    // callbacks whose handler only opens these floaters (red when none is registered)
    const std::vector<std::pair<std::string, std::string>> kCallbackFloaters = {
#define CF_PREFS_CALLBACK_FLOATERS
#include "cf_prefs_wired.inc"
#undef CF_PREFS_CALLBACK_FLOATERS
    };
    const std::set<std::string> kRedNames = {
#define CF_PREFS_RED_NAMES
#include "cf_prefs_wired.inc"
#undef CF_PREFS_RED_NAMES
    };

    const LLColor4 kRedDisabled(0.62f, 0.24f, 0.21f, 1.f);

    std::set<std::string> sRendererClaimed;   // main loop only

    // The views drawn red by the last markUnwired, and what does nothing (the setting, or "" for a control's action):
    // the renderer's Frost Glass preferences draw the same ones red (redReason, port/cf_prefs_model.h)
    std::map<const LLView*, std::string> sRed;
    std::string sReason;

    struct Callback
    {
        std::string function;
        std::string parameter;
    };

    // One named element of a preferences XML file.
    struct Element
    {
        std::string           control;     // control_name
        std::vector<Callback> callbacks;   // commit_callback / on_click
    };
    using Elements = std::map<std::string, Element>;

    bool endsWith(const std::string& s, const std::string& suffix)
    {
        return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    void collect(LLXMLNodePtr node, Elements& out)
    {
        std::string name;
        const bool named = node->getAttributeString("name", name) && !name.empty();
        for (LLXMLNodePtr child = node->getFirstChild(); child.notNull(); child = child->getNextSibling())
        {
            const std::string tag = child->getName() ? child->getName()->mString : std::string();
            if (endsWith(tag, "commit_callback") || endsWith(tag, "on_click"))
            {
                Callback cb;
                if (named && child->getAttributeString("function", cb.function))
                {
                    child->getAttributeString("parameter", cb.parameter);
                    out[name].callbacks.push_back(cb);
                }
            }
            else
            {
                collect(child, out);
            }
        }
        std::string control;
        if (named && node->getAttributeString("control_name", control) && !control.empty())
        {
            out[name].control = control;
        }
    }

    bool callbackRed(const Callback& cb)
    {
        if (cb.function == "Floater.Show" || cb.function == "Floater.Toggle" || cb.function == "Floater.ToggleOrBringToFront")
        {
            // libcrystalfrost: the chat windows are the renderer's (cf::chat::isRendererWindow, port/cf_chat_model.h)
            return !LLFloaterReg::isRegistered(cb.parameter) && !cf::chat::isRendererWindow(cb.parameter);
        }
        if (kRedCallbacks.count(cb.function))
        {
            return true;
        }
        bool any = false;
        bool all_missing = true;
        for (const auto& [function, floater] : kCallbackFloaters)
        {
            if (function == cb.function)
            {
                any = true;
                all_missing = all_missing && !LLFloaterReg::isRegistered(floater) && !cf::chat::isRendererWindow(floater);
            }
        }
        return any && all_missing;
    }

    bool settingWired(const std::string& setting)
    {
        return kWiredSettings.count(setting) || sRendererClaimed.count(setting);
    }

    // The controls a user sets; containers, text and lists are not judged.
    bool isJudged(LLView* view)
    {
        return dynamic_cast<LLCheckBoxCtrl*>(view) || dynamic_cast<LLRadioGroup*>(view)
            || dynamic_cast<LLSliderCtrl*>(view) || dynamic_cast<LLMultiSliderCtrl*>(view)
            || dynamic_cast<LLSpinCtrl*>(view) || dynamic_cast<LLComboBox*>(view)
            || dynamic_cast<LLLineEditor*>(view) || dynamic_cast<LLColorSwatchCtrl*>(view)
            || dynamic_cast<LLButton*>(view);
    }

    // The control's text, and every text inside it (a combo box's button, a swatch's caption, radio items).
    void paint(LLView* view)
    {
        sRed[view] = sReason;
        const LLUIColor red(cf::menu::redColor());
        const LLUIColor red_disabled(kRedDisabled);
        if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(view))
        {
            check->setEnabledColor(red);
            check->setDisabledColor(red_disabled);
            check->setEnabled(check->getEnabled());   // applies the label colour
        }
        else if (LLSliderCtrl* slider = dynamic_cast<LLSliderCtrl*>(view))
        {
            slider->setLabelColor(red);
            slider->setDisabledLabelColor(red_disabled);
            slider->setEnabled(slider->getEnabled());
        }
        else if (LLMultiSliderCtrl* multi = dynamic_cast<LLMultiSliderCtrl*>(view))
        {
            multi->setLabelColor(red);
            multi->setDisabledLabelColor(red_disabled);
            multi->setEnabled(multi->getEnabled());
        }
        else if (LLSpinCtrl* spin = dynamic_cast<LLSpinCtrl*>(view))
        {
            spin->setLabelColor(red);
            spin->setDisabledLabelColor(red_disabled);
        }
        else if (LLButton* button = dynamic_cast<LLButton*>(view))
        {
            button->setUnselectedLabelColor(red);
            button->setSelectedLabelColor(red);
            button->setDisabledLabelColor(red_disabled);
            button->setDisabledSelectedLabelColor(red_disabled);
        }
        else if (LLLineEditor* line = dynamic_cast<LLLineEditor*>(view))
        {
            line->setFgColor(red);
            line->setReadOnlyFgColor(red_disabled);
            line->setTentativeFgColor(red_disabled);
        }
        else if (LLTextBase* text = dynamic_cast<LLTextBase*>(view))
        {
            text->setColor(red);
            text->setReadOnlyColor(red_disabled);
        }
        for (LLView* child : *view->getChildList())
        {
            paint(child);
        }
    }

    bool isJudged(LLView* view);

    // A control's labels are the texts written before it in the XML, back to the previous control, that sit to
    // its left on the same row or just above it, left-aligned (a value readout of the previous slider sits to that
    // slider's right, so it is not taken). Children are kept newest first (LLView::addChild pushes to the
    // front), so the texts before it in the XML come after it in the parent's list.
    void paintLabel(LLView* view)
    {
        LLView* parent = view->getParent();
        if (!parent)
        {
            return;
        }
        const LLRect ctrl = view->getRect();
        const LLView::child_list_t& children = *parent->getChildList();
        auto it = std::find(children.begin(), children.end(), view);
        if (it == children.end())
        {
            return;
        }
        for (++it; it != children.end(); ++it)
        {
            LLView* previous = *it;
            if (isJudged(previous) && !dynamic_cast<LLButton*>(previous))   // a button beside a row is no boundary
            {
                return;
            }
            LLTextBox* text = dynamic_cast<LLTextBox*>(previous);
            if (!text || !text->getVisible())
            {
                continue;
            }
            const LLRect r = text->getRect();
            const bool same_row = r.mBottom < ctrl.mTop && r.mTop > ctrl.mBottom && r.mRight <= ctrl.mLeft + 4;
            // a heading above the control ends with a colon ("Shadows:"); a scale's tick labels do not
            std::string words = text->getText();
            while (!words.empty() && std::isspace((unsigned char)words.back()))
            {
                words.pop_back();
            }
            const bool above = r.mBottom >= ctrl.mTop - 2 && r.mBottom - ctrl.mTop <= 24
                               && std::abs(r.mLeft - ctrl.mLeft) <= 16 && !words.empty() && words.back() == ':';
            if (same_row || above)
            {
                paint(text);
            }
        }
    }

    struct Walk
    {
        std::map<std::string, Elements> files;   // XML file -> its named elements
        std::map<LLPanel*, std::pair<S32, S32>> panelCounts;   // tab panel -> judged, red
        S32 red = 0;
        S32 judged = 0;
    };

    std::string baseName(const std::string& path)
    {
        const size_t slash = path.find_last_of("/\\");
        return slash == std::string::npos ? path : path.substr(slash + 1);
    }

    bool judgeRed(LLUICtrl* ctrl, const Elements* elements)
    {
        const Element* element = nullptr;
        if (elements)
        {
            auto it = elements->find(ctrl->getName());
            if (it != elements->end())
            {
                element = &it->second;
            }
        }
        std::string setting;
        if (LLControlVariable* control = ctrl->getControlVariable())
        {
            setting = control->getName();
        }
        else if (element)
        {
            setting = element->control;
        }
        bool wiring_callback = false;
        bool red_callback = false;
        if (element)
        {
            for (const Callback& cb : element->callbacks)
            {
                wiring_callback = wiring_callback || kWiringCallbacks.count(cb.function);
                red_callback = red_callback || callbackRed(cb);
            }
        }
        if (!setting.empty())
        {
            return !settingWired(setting) && !wiring_callback;
        }
        if (element && !element->callbacks.empty())
        {
            return red_callback;
        }
        return kRedNames.count(ctrl->getName()) != 0;
    }

    void walk(LLView* view, const Elements* elements, LLPanel* tab_panel, Walk& w)
    {
        if (LLPanel* panel = dynamic_cast<LLPanel*>(view))
        {
            const std::string file = baseName(panel->getXMLFilename());
            auto it = w.files.find(file);
            if (it != w.files.end())
            {
                elements = &it->second;
            }
            if (dynamic_cast<LLTabContainer*>(panel->getParent()))
            {
                tab_panel = panel;
            }
        }
        // the tab buttons themselves are judged by their panels
        const std::string& name = view->getName();
        if (dynamic_cast<LLButton*>(view) && (name.rfind("vtab_", 0) == 0 || name.rfind("htab_", 0) == 0))
        {
            return;
        }
        if (isJudged(view))
        {
            LLUICtrl* ctrl = static_cast<LLUICtrl*>(view);
            const bool red = judgeRed(ctrl, elements);
            LL_DEBUGS("PrefsUnwired") << (red ? "red   " : "wired ") << ctrl->getName() << " ("
                                      << (ctrl->getControlVariable() ? ctrl->getControlVariable()->getName() : std::string("-"))
                                      << ") " << ctrl->getPathname() << LL_ENDL;
            ++w.judged;
            if (tab_panel)
            {
                ++w.panelCounts[tab_panel].first;
            }
            if (red)
            {
                ++w.red;
                if (tab_panel)
                {
                    ++w.panelCounts[tab_panel].second;
                }
                sReason = ctrl->getControlVariable() ? ctrl->getControlVariable()->getName() : std::string();
                paint(view);
                paintLabel(view);
                sReason.clear();
            }
            return;   // a control's parts are not controls of their own
        }
        for (LLView* child : *view->getChildList())
        {
            walk(child, elements, tab_panel, w);
        }
    }
}

void setRendererClaimed(const std::string& setting)
{
    sRendererClaimed.insert(setting);
}

void clearRendererClaimed()
{
    sRendererClaimed.clear();
}

bool isSettingWired(const std::string& setting)
{
    return settingWired(setting);
}

bool redReason(const LLView* view, std::string& reason)
{
    auto it = sRed.find(view);
    if (it == sRed.end())
    {
        return false;
    }
    reason = it->second;
    return true;
}

void markUnwired(LLFloater* preferences)
{
    if (!preferences)
    {
        return;
    }
    sRed.clear();
    Walk w;
    std::vector<std::string> files = { "floater_preferences.xml" };
    {
        LLXMLNodePtr root;
        if (LLUICtrlFactory::getLayeredXMLNode("floater_preferences.xml", root))
        {
            collect(root, w.files["floater_preferences.xml"]);
            // the tabs' panel files
            std::vector<LLXMLNodePtr> stack = { root };
            while (!stack.empty())
            {
                LLXMLNodePtr node = stack.back();
                stack.pop_back();
                std::string file;
                if (node->getAttributeString("filename", file) && !file.empty())
                {
                    files.push_back(file);
                }
                for (LLXMLNodePtr child = node->getFirstChild(); child.notNull(); child = child->getNextSibling())
                {
                    stack.push_back(child);
                }
            }
        }
    }
    for (size_t i = 1; i < files.size(); ++i)
    {
        LLXMLNodePtr root;
        if (LLUICtrlFactory::getLayeredXMLNode(files[i], root))
        {
            collect(root, w.files[files[i]]);
        }
    }

    walk(preferences, &w.files["floater_preferences.xml"], nullptr, w);

    // A tab with nothing that works is red too.
    S32 red_tabs = 0;
    for (const auto& [panel, counts] : w.panelCounts)
    {
        if (counts.first > 0 && counts.first == counts.second)
        {
            if (LLTabContainer* tabs = dynamic_cast<LLTabContainer*>(panel->getParent()))
            {
                for (const char* prefix : { "vtab_", "htab_" })
                {
                    if (LLButton* button = tabs->findChild<LLButton>(prefix + panel->getName()))
                    {
                        paint(button);
                        ++red_tabs;
                    }
                }
            }
        }
    }
    LL_INFOS("libcrystalfrost") << "[prefs] " << w.red << " of " << w.judged << " preference controls do nothing here "
                             << "(drawn red); " << red_tabs << " tabs" << LL_ENDL;
}

}} // namespace cf::prefs
