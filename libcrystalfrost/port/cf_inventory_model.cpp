/*
 * libcrystalfrost - the inventory floaters' model: the channel "inventory" (port/cf_inventory_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_inventory_model.h"

#include "cf_dnd_model.h"
#include "cf_folder_rows.h"
#include "cf_popup_mirror.h"
#include "cf_prefs_unwired.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "fsinventorycustomtabs.h"
#include "llbutton.h"
#include "llcontrol.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfolderview.h"
#include "llinventorypanel.h"
#include "llpanelmaininventory.h"
#include "lltabcontainer.h"
#include "lltextbox.h"
#include "lluictrl.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace cf
{
namespace inventory
{
namespace
{
    const char* CHANNEL = "inventory";
    // llviewerfloaterreg.cpp: the main inventory and the windows "New Inventory Window" opens
    // (LLSidepanelInventory::createSecondaryInventoryWindow); both build floater_my_inventory.xml
    const char* INSTANCES[] = { "inventory", "secondary_inventory" };
    const char* FILTER_TABS = "inventory filter tabs";

    // Widgets whose targets are not ported yet: they draw red in the renderer.
    const std::map<std::string, std::string> UNPORTED = {
        { "comb_gallery_view_inv", "the inventory gallery (thumbnails)" },
        { "gallery_view_inv", "the inventory gallery (thumbnails)" },
        { "gallery_view_btn", "the inventory gallery (thumbnails)" },
        { "combination_btn", "the inventory gallery (thumbnails)" },
    };

    bool sOwns = false;
    cf::popups::Mirror sPopups(CHANNEL);   // the folder views' right-click menus

    struct Window
    {
        LLHandle<LLFloater> floater;
        cf::mirror::ViewMirror mirror;
        std::map<std::string, cf::folder_rows::Publisher> panels;
        bool visible = false;
        bool published = false;
        std::string title;
        std::string tabs;       // notation of the last "tabs"
        std::string added;      // notation of the last "added_panels"
    };
    std::map<std::string, std::unique_ptr<Window>> sWindows;   // by id

    std::string idOf(LLFloater* floater)
    {
        return floater->getInstanceName() + ":" + floater->getKey().asString();
    }

    bool isInventoryFloater(const LLFloater* floater)
    {
        if (!floater)
        {
            return false;
        }
        for (const char* name : INSTANCES)
        {
            if (const_cast<LLFloater*>(floater)->getInstanceName() == name)
            {
                return true;
            }
        }
        return false;
    }

    void publishKind(const char* kind, const std::string& id)
    {
        LLSD m = LLSD::emptyMap();
        m["kind"] = kind;
        m["id"] = id;
        cf::uimodel::publish(CHANNEL, m);
    }

    // The floaters llui has now (their windows bound to them).
    void track()
    {
        std::set<std::string> live;
        for (const char* name : INSTANCES)
        {
            for (LLFloater* floater : LLFloaterReg::getFloaterList(name))
            {
                const std::string id = idOf(floater);
                live.insert(id);
                std::unique_ptr<Window>& w = sWindows[id];
                if (!w || w->floater.get() != floater)
                {
                    w = std::make_unique<Window>();
                    w->floater = floater->getHandle();
                    // the inventory panels' folder views are published as "panels" rows
                    w->mirror.setSkip([](LLView* view) { return dynamic_cast<LLInventoryPanel*>(view) != nullptr; });
                    w->mirror.setRoot(floater);
                }
            }
        }
        for (auto it = sWindows.begin(); it != sWindows.end();)
        {
            if (!live.count(it->first) || !it->second->floater.get())
            {
                if (it->second->visible)
                {
                    publishKind("close", it->first);
                }
                it = sWindows.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    void collectPanels(LLView* view, std::vector<LLInventoryPanel*>& out)
    {
        for (LLView* child : *view->getChildList())
        {
            if (LLInventoryPanel* panel = dynamic_cast<LLInventoryPanel*>(child))
            {
                out.push_back(panel);
                continue;
            }
            collectPanels(child, out);
        }
    }

    LLInventoryPanel* findPanel(LLFloater* floater, const std::string& name)
    {
        std::vector<LLInventoryPanel*> panels;
        collectPanels(floater, panels);
        for (LLInventoryPanel* panel : panels)
        {
            if (panel->getName() == name)
            {
                return panel;
            }
        }
        return nullptr;
    }

    LLSD tabsOf(LLFloater* floater)
    {
        LLSD tabs = LLSD::emptyArray();
        LLTabContainer* container = floater->findChild<LLTabContainer>(FILTER_TABS);
        if (!container)
        {
            return tabs;
        }
        for (S32 i = 0; i < container->getTabCount(); ++i)
        {
            LLPanel* panel = container->getPanelByIndex(i);
            if (!panel)
            {
                continue;
            }
            LLSD t = LLSD::emptyMap();
            t["name"] = panel->getName();
            t["label"] = container->getPanelTitle(i);
            t["visible"] = container->getTabVisibility(panel);
            // LLTabContainer::addTabPanel names a tab's button "htab_<panel name>" (setTabButtonVisible hides it)
            LLButton* button = container->findChild<LLButton>("htab_" + panel->getName(), false);
            t["button_visible"] = !button || button->getVisible();
            t["inventory"] = dynamic_cast<LLInventoryPanel*>(panel) != nullptr;
            tabs.append(t);
        }
        return tabs;
    }

    // The inventory panels Firestorm creates in code outside the filter tabs (LLPanelMarketplaceInbox::
    // setupInventoryPanel: "inventory_inbox" from panel_inbox_inventory.xml, at its placeholder's rect)
    LLSD addedPanelsOf(LLFloater* floater)
    {
        LLSD added = LLSD::emptyArray();
        std::vector<LLInventoryPanel*> panels;
        collectPanels(floater, panels);
        for (LLInventoryPanel* panel : panels)
        {
            // (LLUICtrlFactory::createFromFile does not record the file on the panel: the XUI's own panels are told
            // apart by their place, in the filter tabs or panel_main_inventory)
            LLView* parent = panel->getParent();
            bool from_xui = !parent;
            for (LLView* v = parent; v && v != floater && !from_xui; v = v->getParent())
            {
                from_xui = dynamic_cast<LLTabContainer*>(v) || v->getName() == "panel_main_inventory";
            }
            if (from_xui)
            {
                continue;
            }
            LLSD a = LLSD::emptyMap();
            a["name"] = panel->getName();
            a["parent"] = parent->getName();
            const LLRect& r = panel->getRect();
            a["left"] = r.mLeft;
            a["bottom"] = r.mBottom;
            a["width"] = r.getWidth();
            a["height"] = r.getHeight();
            a["visible"] = panel->getVisible();
            added.append(a);
        }
        return added;
    }

    LLSD unportedOf(Window& w)
    {
        LLSD unported = LLSD::emptyMap();
        for (const auto& [name, view] : w.mirror.named())
        {
            // (the settings the floater's controls are bound to are read by Firestorm's own inventory code, which
            // runs here: unlike the preferences' they need no wiring)
            auto known = UNPORTED.find(name);
            if (known != UNPORTED.end())
            {
                unported[name] = known->second;
            }
        }
        return unported;
    }

    void flushWindow(const std::string& id, Window& w)
    {
        LLFloater* floater = w.floater.get();
        const bool visible = floater && floater->getVisible() && !floater->isMinimized();
        if (!visible)
        {
            if (w.visible)
            {
                w.visible = false;
                publishKind("close", id);
            }
            return;
        }
        if (!w.visible)
        {
            w.visible = true;
            w.published = false;
            w.mirror.invalidate();
            for (auto& [name, publisher] : w.panels)
            {
                publisher.reset();
            }
            w.tabs.clear();
            w.added.clear();
            LLSD open = LLSD::emptyMap();
            open["kind"] = "open";
            open["id"] = id;
            open["title"] = floater->getCurrentTitle();
            cf::uimodel::publish(CHANNEL, open);
        }

        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = floater->getCurrentTitle();
        if (!w.published || title != w.title)
        {
            w.title = title;
            message["title"] = title;
            any = true;
        }
        LLSD tabs = tabsOf(floater);
        std::string notation = ll_pretty_print_sd(tabs);
        if (notation != w.tabs)
        {
            w.tabs = notation;
            message["tabs"] = tabs;
            any = true;
        }
        LLSD added = addedPanelsOf(floater);
        notation = ll_pretty_print_sd(added);
        if (notation != w.added)
        {
            w.added = notation;
            message["added_panels"] = added;
            any = true;
        }
        LLSD widgets = w.mirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        std::vector<LLInventoryPanel*> panels;
        collectPanels(floater, panels);
        LLSD rows = LLSD::emptyMap();
        for (LLInventoryPanel* panel : panels)
        {
            LLFolderView* root = panel->getRootFolder();
            if (!root || !panel->isInVisibleChain())
            {
                continue;
            }
            LLSD changed = w.panels[panel->getName()].changed(root, root->findChild<LLTextBox>(panel->getName(), false));
            if (changed.isDefined())
            {
                rows[panel->getName()] = changed;
            }
        }
        if (rows.size() > 0)
        {
            message["panels"] = rows;
            any = true;
        }
        if (!w.published)
        {
            message["unported"] = unportedOf(w);
            any = true;
        }
        if (any)
        {
            message["kind"] = "state";
            message["id"] = id;
            cf::uimodel::publish(CHANNEL, message);
        }
        w.published = true;
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        track();
        for (auto& [id, w] : sWindows)
        {
            flushWindow(id, *w);
        }
        sPopups.flush();
    }

    Window* windowOf(const LLSD& in)
    {
        auto it = sWindows.find(in["id"].asString());
        return it != sWindows.end() && it->second->floater.get() ? it->second.get() : nullptr;
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            sWindows.clear();   // bind again: everything is published anew
            sPopups.reset();
            return;
        }
        if (!sOwns || sPopups.handleAction(in))
        {
            return;
        }
        if (action == "open")
        {
            // CF-DEVIATION: the renderer opened its main inventory window (it owns the window's visibility); the
            // floater follows so its state is published. Not focused: the renderer's window has the focus.
            LLFloaterReg::showInstance("inventory", LLSD(), false);
            return;
        }
        track();
        Window* w = windowOf(in);
        LLFloater* floater = w ? w->floater.get() : nullptr;
        if (!floater)
        {
            return;
        }
        if (action == "close")
        {
            floater->closeFloater();
        }
        else if (action == "rect")
        {
            // the renderer's window: llui's popups of the floater open there (LLFloater::setShape; the floater's
            // views follow it as when the user drags or resizes it)
            const S32 left = in["left"].asInteger();
            const S32 bottom = in["bottom"].asInteger();
            const S32 width = llmax(in["width"].asInteger(), 1);
            const S32 height = llmax(in["height"].asInteger(), 1);
            LLRect r(left, bottom + height, left + width, bottom);
            if (r != floater->getRect())
            {
                floater->setShape(r);
            }
        }
        else if (action == "active_panel")
        {
            // CF-DEVIATION: the renderer owns which filter tab shows and tells which one it is: the tab container's
            // own click (LLTabContainer::selectTab commits: LLPanelMainInventory::onFilterSelected sets the active
            // panel, its filter, the finder, the custom tabs' bookkeeping) runs as Firestorm's tab click did
            LLTabContainer* tabs = floater->findChild<LLTabContainer>(FILTER_TABS);
            const std::string name = in["panel"].asString();
            LLPanel* current = tabs ? tabs->getCurrentPanel() : nullptr;
            if (tabs && !name.empty() && (!current || current->getName() != name))
            {
                tabs->selectTabByName(name);
            }
        }
        else if (action == "add_custom_tab" || action == "show_hidden_tabs")
        {
            // CF-DEVIATION: the "+" tab's and the hidden tabs' tab buttons are actions in the renderer, not tabs
            LLPanelMainInventory* main = floater->findChild<LLPanelMainInventory>("panel_main_inventory");
            if (main)
            {
                sPopups.capture();   // the hidden tabs' menu
                if (action == "add_custom_tab")
                {
                    FSInventoryCustomTabs::addTabClicked(main);
                }
                else
                {
                    FSInventoryCustomTabs::showHiddenTabsClicked(main);
                }
                sPopups.adopt();
            }
        }
        else if (action == "inv_mouse")
        {
            LLInventoryPanel* panel = findPanel(floater, in["panel"].asString());
            if (panel && panel->getRootFolder())
            {
                // a right click opens the folder view's context menu (LLFolderView::handleRightMouseDown)
                sPopups.capture();
                cf::folder_rows::mouse(panel->getRootFolder(), in);
                sPopups.adopt();
            }
        }
        else
        {
            // a menu button (the gear and View buttons: LLMenuButton) opens its menu: drawn by the renderer
            sPopups.capture();
            if (!w->mirror.handleAction(in))
            {
                LL_WARNS("UIModel") << CHANNEL << ": unknown action " << action << LL_ENDL;
            }
            sPopups.adopt();
        }
    }

    // port/cf_dnd_model.h: {channel: "inventory", id, panel}: the panel's folder view
    LLView* dropTarget(const LLSD& target)
    {
        if (!sOwns)
        {
            return nullptr;
        }
        track();
        Window* w = windowOf(target);
        LLFloater* floater = w ? w->floater.get() : nullptr;
        if (!floater)
        {
            return nullptr;
        }
        if (target.has("panel"))
        {
            LLInventoryPanel* panel = findPanel(floater, target["panel"].asString());
            return panel ? panel->getRootFolder() : nullptr;
        }
        // another view of the floater by its published name (the tool walks up from it)
        return w->mirror.find(target["name"].asString());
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
    cf::dnd::registerResolver(CHANNEL, &dropTarget);
}

bool rendererOwns(const LLFloater* floater)
{
    return sOwns && isInventoryFloater(floater);
}

void noteEvent(LLView* view, const std::string& event, const LLSD& fields)
{
    LLFloater* floater = view ? view->getParentByType<LLFloater>() : nullptr;
    if (!floater || !rendererOwns(floater))
    {
        return;
    }
    LLSD m = fields.isMap() ? fields : LLSD::emptyMap();
    m["kind"] = "event";
    m["id"] = idOf(floater);
    m["event"] = event;
    cf::uimodel::publish(CHANNEL, m);
}
}
}
