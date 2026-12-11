/*
 * libcrystalfrost - llui's popup menus drawn by the renderer (port/cf_popup_mirror.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_popup_mirror.h"

#include "cf_ui_model.h"
#include "llmenugl.h"

#include <algorithm>

namespace cf
{
namespace popups
{
namespace
{
    std::vector<Mirror*>& mirrors()
    {
        static std::vector<Mirror*> sMirrors;
        return sMirrors;
    }

    std::set<LLView*> visibleMenus()
    {
        std::set<LLView*> out;
        if (LLView* holder = LLMenuGL::sMenuContainer)
        {
            for (LLView* child : *holder->getChildList())
            {
                if (dynamic_cast<LLMenuGL*>(child) && child->getVisible())
                {
                    out.insert(child);
                }
            }
        }
        return out;
    }

    LLMenuGL* branchOf(LLMenuItemGL* item)
    {
        if (LLMenuItemBranchGL* b = dynamic_cast<LLMenuItemBranchGL*>(item))
        {
            return b->getBranch();
        }
        if (LLContextMenuBranch* c = dynamic_cast<LLContextMenuBranch*>(item))
        {
            return c->getBranch();
        }
        return nullptr;
    }

    LLSD itemsOf(LLMenuGL* menu, int depth)
    {
        LLSD items = LLSD::emptyArray();
        S32 index = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            LLSD i = LLSD::emptyMap();
            i["index"] = index++;
            i["name"] = item->getName();
            LLMenuGL* branch = branchOf(item);
            if (dynamic_cast<LLMenuItemSeparatorGL*>(item))
            {
                i["kind"] = "separator";
            }
            else if (branch)
            {
                i["kind"] = "branch";
                // only a submenu the user can open: llui evaluates a submenu's items (their enable / check
                // callbacks) when it opens, and a hidden one's may rely on what its menu's owner set up for it
                // (LLFolderBridge::sSelf for "upload_def": Inventory.FileUploadLocation.Check)
                if (depth < 8 && item->getVisible() && item->getEnabled())
                {
                    // what llui evaluates when the submenu opens (the labels and the items' enable / check callbacks)
                    branch->buildDrawLabels();
                    i["items"] = itemsOf(branch, depth + 1);
                }
            }
            else if (dynamic_cast<LLMenuItemCheckGL*>(item))
            {
                i["kind"] = "check";
            }
            else
            {
                i["kind"] = "call";
            }
            i["label"] = item->getLabel();
            i["enabled"] = item->getEnabled();
            i["visible"] = item->getVisible();
            i["checked"] = (bool)item->getValue().asBoolean();
            items.append(i);
        }
        return items;
    }

    std::string notation(const LLSD& sd)
    {
        return ll_pretty_print_sd(sd);
    }
}

Mirror::Mirror(const std::string& channel) : mChannel(channel)
{
    mirrors().push_back(this);
}

Mirror::~Mirror()
{
    auto& all = mirrors();
    all.erase(std::remove(all.begin(), all.end(), this), all.end());
}

void Mirror::capture()
{
    mBefore = visibleMenus();
}

void Mirror::adopt()
{
    for (LLView* view : visibleMenus())
    {
        if (mBefore.count(view))
        {
            continue;
        }
        bool known = false;
        for (const Popup& p : mPopups)
        {
            known = known || p.menu.get() == view;
        }
        if (known)
        {
            continue;
        }
        LLMenuGL* menu = static_cast<LLMenuGL*>(view);
        Popup p;
        p.id = mNext++;
        p.menu = view->getHandle();
        menu->buildDrawLabels();
        LLSD items = itemsOf(menu, 0);
        p.published = notation(items);
        mPopups.push_back(p);
        LLSD m = LLSD::emptyMap();
        m["kind"] = "popup";
        m["id"] = p.id;
        m["items"] = items;
        LLRect screen = menu->calcScreenRect();
        m["left"] = screen.mLeft;
        m["top"] = screen.mTop;
        cf::uimodel::publish(mChannel, m);
    }
    mBefore.clear();
}

void Mirror::flush()
{
    for (auto it = mPopups.begin(); it != mPopups.end();)
    {
        LLMenuGL* menu = dynamic_cast<LLMenuGL*>(it->menu.get());
        if (!menu || menu->isDead() || !menu->getVisible())
        {
            LLSD m = LLSD::emptyMap();
            m["kind"] = "popup_close";
            m["id"] = it->id;
            cf::uimodel::publish(mChannel, m);
            it = mPopups.erase(it);
            continue;
        }
        // what llui's draw evaluates every frame while the menu shows (LLMenuItemGL::buildDrawLabel)
        menu->buildDrawLabels();
        LLSD items = itemsOf(menu, 0);
        std::string now = notation(items);
        if (now != it->published)
        {
            it->published = now;
            LLSD m = LLSD::emptyMap();
            m["kind"] = "popup_items";
            m["id"] = it->id;
            m["items"] = items;
            cf::uimodel::publish(mChannel, m);
        }
        ++it;
    }
}

bool Mirror::handleAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action != "popup_click" && action != "popup_close")
    {
        return false;
    }
    const int id = in["id"].asInteger();
    for (Popup& p : mPopups)
    {
        if (p.id != id)
        {
            continue;
        }
        LLMenuGL* menu = dynamic_cast<LLMenuGL*>(p.menu.get());
        if (!menu || !menu->getVisible())
        {
            return true;
        }
        if (action == "popup_close")
        {
            menu->setVisible(false);
            return true;
        }
        // down the submenus to the chosen item
        LLMenuGL* level = menu;
        LLMenuItemGL* item = nullptr;
        const LLSD& path = in["path"];
        for (S32 depth = 0; level && depth < (S32)path.size(); ++depth)
        {
            S32 want = path[depth].asInteger();
            S32 i = 0;
            item = nullptr;
            for (LLMenuItemGL* candidate : *level->getItems())
            {
                if (i++ == want)
                {
                    item = candidate;
                    break;
                }
            }
            if (!item)
            {
                break;
            }
            level = depth + 1 < (S32)path.size() ? branchOf(item) : nullptr;
        }
        // LLMenuItemGL::handleMouseUp: llui would not commit a disabled or hidden item, nor a branch
        if (item && item->getEnabled() && item->getVisible() && !branchOf(item))
        {
            LLMenuHolderGL::setActivatedItem(item);
            item->onCommit();
        }
        // an item that doesn't close the menus itself (a check item of a context menu): close them as a click does
        if (menu->getVisible())
        {
            LLMenuGL::sMenuContainer->hideMenus();
        }
        return true;
    }
    return true;
}

void Mirror::reset()
{
    mPopups.clear();
    mBefore.clear();
}

void Mirror::beforeDrawAll()
{
    for (Mirror* m : mirrors())
    {
        for (Popup& p : m->mPopups)
        {
            LLView* menu = p.menu.get();
            p.hidden = menu && menu->getVisible();
            if (p.hidden)
            {
                // LLView's own flag only: LLContextMenu::setVisible(false) would close the menu (hide())
                menu->LLView::setVisible(false);
            }
        }
    }
}

void Mirror::afterDrawAll()
{
    for (Mirror* m : mirrors())
    {
        for (Popup& p : m->mPopups)
        {
            LLView* menu = p.menu.get();
            if (p.hidden && menu)
            {
                menu->LLView::setVisible(true);
            }
            p.hidden = false;
        }
    }
}
}
}
