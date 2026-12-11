/**
 * libcrystalfrost: right-click menu items whose Firestorm handler is not ported (see cf_menu_unported.h).
 *
 * An item is "not ported" when its on_click callback:
 *  - is one of the stubs in port/llviewermenu.cpp (cf_menu_unported_list.inc, generated);
 *  - is not registered at all (its handler was not ported);
 *  - opens a floater, by Floater.Show / Floater.Toggle or from its handler (cf_menu_floaters.inc, generated),
 *    that is not registered with LLFloaterReg.
 * The item -> callback mapping comes from the menus' XUI files, read the way the menus are built.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_chat_model.h"  // libcrystalfrost: the chat windows are the renderer's
#include "cf_menu_unported.h"

#include "llfloaterreg.h"
#include "llmenugl.h"
#include "lluictrl.h"
#include "lluictrlfactory.h"
#include "llxmlnode.h"
#include "piemenu.h"
#include "pieslice.h"
#include "llviewermenu.h"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cf { namespace menu {

namespace
{
    const std::set<std::string> kUnported = {
#include "cf_menu_unported_list.inc"
    };

    const std::vector<std::pair<std::string, std::string>> kFloaters = {
#include "cf_menu_floaters.inc"
    };

    // The right-click menus init_menus() builds (port/llviewermenu.cpp).
    const char* const kMenuFiles[] = {
        "menu_pie_object.xml", "menu_pie_avatar_self.xml", "menu_pie_avatar_other.xml", "menu_pie_attachment_self.xml",
        "menu_pie_attachment_other.xml", "menu_pie_land.xml", "menu_pie_mute_particle.xml", "menu_object.xml",
        "menu_avatar_self.xml", "menu_avatar_other.xml", "menu_attachment_self.xml", "menu_attachment_other.xml",
        "menu_land.xml", "menu_mute_particle.xml",
        "menu_viewer.xml",  // the menu bar
    };

    const LLColor4 kRed(1.f, 0.36f, 0.30f, 1.f);
    const LLColor4 kRedDisabled(0.62f, 0.24f, 0.21f, 1.f);

    std::set<const LLView*> sRedViews;

    // llui is compiled unmodified and keeps a menu item's colours protected, with no setter. A pointer to member
    // named through a derived class is the standard way to reach them from outside.
    struct ItemColors : public LLMenuItemGL
    {
        static LLUIColor LLMenuItemGL::* enabledColor() { return &ItemColors::mEnabledColor; }
        static LLUIColor LLMenuItemGL::* disabledColor() { return &ItemColors::mDisabledColor; }
    };

    struct Callback
    {
        std::string function;
        std::string parameter;
    };

    // item name -> its on_click callbacks, from every menu file (a name can appear in several files)
    void collect(LLXMLNodePtr node, std::map<std::string, std::vector<Callback>>& out)
    {
        for (LLXMLNodePtr child = node->getFirstChild(); child.notNull(); child = child->getNextSibling())
        {
            const std::string tag = child->getName() ? child->getName()->mString : std::string();
            static const std::string kOnClick = ".on_click";
            if (tag.size() > kOnClick.size() && tag.compare(tag.size() - kOnClick.size(), kOnClick.size(), kOnClick) == 0)
            {
                std::string name;
                Callback cb;
                if (node->getAttributeString("name", name) && child->getAttributeString("function", cb.function))
                {
                    child->getAttributeString("parameter", cb.parameter);
                    out[name].push_back(cb);
                }
            }
            else
            {
                collect(child, out);
            }
        }
    }

    bool isFloaterCallback(const std::string& function)
    {
        return function == "Floater.Show" || function == "Floater.Toggle" || function == "Floater.ToggleOrBringToFront";
    }

    bool unported(const Callback& cb)
    {
        if (cb.function.empty())
        {
            return false;
        }
        // Advanced > Rendering Types: the handler is ported, but the renderer honours only the particles' types so far
        if (cb.function == "Advanced.ToggleRenderType" && cb.parameter == "particles")
        {
            return false;
        }
        if (kUnported.count(cb.function))
        {
            return true;
        }
        if (isFloaterCallback(cb.function))
        {
            // libcrystalfrost: the chat windows are the renderer's (cf::chat::isRendererWindow, port/cf_chat_model.h)
            return !LLFloaterReg::isRegistered(cb.parameter) && !cf::chat::isRendererWindow(cb.parameter);
        }
        if (!LLUICtrl::CommitCallbackRegistry::getValue(cb.function))
        {
            return true;    // the handler was not ported, so nothing registered it
        }
        bool any = false;
        bool all_missing = true;
        for (const auto& [function, floater] : kFloaters)
        {
            if (function == cb.function)
            {
                any = true;
                all_missing = all_missing && !LLFloaterReg::isRegistered(floater) && !cf::chat::isRendererWindow(floater);
            }
        }
        return any && all_missing;
    }

    // A name used by several items is red only when every one of their callbacks is not ported.
    bool allUnported(const std::vector<Callback>& cbs)
    {
        for (const Callback& cb : cbs)
        {
            if (!unported(cb))
            {
                return false;
            }
        }
        return !cbs.empty();
    }

    void mark(LLView* view, const std::map<std::string, std::vector<Callback>>& items, S32& count,
              std::set<std::string>& callbacks, std::set<const LLView*>& seen)
    {
        if (!view || !seen.insert(view).second)
        {
            return;
        }
        auto it = items.find(view->getName());
        if (it != items.end() && allUnported(it->second))
        {
            const Callback& cb = it->second.front();
            callbacks.insert(cb.parameter.empty() ? cb.function : cb.function + "(" + cb.parameter + ")");
            if (PieSlice* slice = dynamic_cast<PieSlice*>(view))
            {
                sRedViews.insert(slice);
                ++count;
            }
            else if (LLMenuItemGL* item = dynamic_cast<LLMenuItemGL*>(view))
            {
                item->*ItemColors::enabledColor() = LLUIColor(kRed);
                item->*ItemColors::disabledColor() = LLUIColor(kRedDisabled);
                ++count;
            }
        }
        for (LLView* child : *view->getChildList())
        {
            mark(child, items, count, callbacks, seen);
        }
        // a branch item's menu is not its child (it lives in the menu holder): follow it
        if (LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(view))
        {
            mark(branch->getBranch(), items, count, callbacks, seen);
        }
        else if (LLContextMenuBranch* context_branch = dynamic_cast<LLContextMenuBranch*>(view))
        {
            mark(context_branch->getBranch(), items, count, callbacks, seen);
        }
    }
}

void notPorted(const char* what)
{
    LL_WARNS("libcrystalfrost") << "[menu] not ported: " << what << LL_ENDL;
}

void markMenus()
{
    std::map<std::string, std::vector<Callback>> items;
    for (const char* file : kMenuFiles)
    {
        LLXMLNodePtr root;
        if (LLUICtrlFactory::getLayeredXMLNode(file, root))
        {
            collect(root, items);
        }
    }
    sRedViews.clear();
    S32 count = 0;
    std::set<std::string> callbacks;
    std::set<const LLView*> seen;
    mark(gMenuHolder, items, count, callbacks, seen);
    mark(gMenuBarView, items, count, callbacks, seen);
    std::string list;
    for (const std::string& cb : callbacks)
    {
        list += (list.empty() ? "" : ", ") + cb;
    }
    LL_INFOS("libcrystalfrost") << "[menu] " << count << " menu items are not ported (drawn red): " << list
                             << LL_ENDL;
}

bool isRed(const LLView* view)
{
    return sRedViews.count(view) != 0;
}

const LLColor4& redColor()
{
    return kRed;
}

}} // namespace cf::menu
