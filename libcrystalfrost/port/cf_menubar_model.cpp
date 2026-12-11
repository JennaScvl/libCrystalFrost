/*
 * libcrystalfrost - the top menu bar's model: the channel "menubar" (port/cf_menubar_model.h). Firestorm's LLMenuBarGL
 * (gMenuBarView) and its menus stay the logic; the renderer draws them, and its opens, closes and clicks come back
 * here as the llui calls Firestorm makes for the same input (LLMenuGL::buildDrawLabels when a menu is arranged and
 * drawn, LLMenuItemGL::handleMouseUp's onCommit).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_menubar_model.h"

#include "cf_ui_model.h"
#include "seams/cf_menu_unported.h"
#include "cf_view_mirror.h"

#include "llfontgl.h"
#include "llkeyboard.h"
#include "llmenugl.h"
#include "llui.h"
#include "llviewermenu.h"
#include "llwindow.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <vector>

namespace cf
{
namespace menubar
{
const std::string CHANNEL = "menubar";

namespace
{
    bool sOwns = false;
    bool sTreeDirty = true;                 // publish the whole tree at the next flush
    LLHandle<LLView> sPublishedBar;         // the bar the last "tree" described

    struct ItemState
    {
        std::string label;
        std::string accel;
        bool        visible = true;
        bool        enabled = true;
        bool        checked = false;
        bool        unported = false;
        bool        found = false;      // the status bar's menu search matched it (SearchableControl::getHighlighted)

        bool operator==(const ItemState& o) const
        {
            return label == o.label && accel == o.accel && visible == o.visible && enabled == o.enabled
                && checked == o.checked && unported == o.unported && found == o.found;
        }
    };

    // What the renderer was last told, per item and per menu (its items' structure).
    std::map<const LLView*, ItemState>   sStates;
    std::map<const LLView*, std::string> sStructure;

    // The menus the renderer has open or torn off (evaluated every frame, as llui's draw evaluates them).
    std::vector<LLHandle<LLView>> sOpen;
    std::vector<LLHandle<LLView>> sTornOff;

    // The library's own highlight / keyboard mode, as last published.
    LLHandle<LLView> sPublishedHighlight;
    bool             sPublishedKeyboardMode = false;

    // llui is compiled unmodified and keeps these protected; a pointer to member named through a derived class reads
    // them (neither class is instantiated here).
    struct ItemAccess : public LLMenuItemGL
    {
        static KEY LLMenuItemGL::* acceleratorKey() { return &ItemAccess::mAcceleratorKey; }
        static MASK LLMenuItemGL::* acceleratorMask() { return &ItemAccess::mAcceleratorMask; }
    };

    struct MenuAccess : public LLMenuGL
    {
        static U32 LLMenuGL::* maxScrollableItems() { return &MenuAccess::mMaxScrollableItems; }
        static U32 LLMenuGL::* preferredWidth() { return &MenuAccess::mPreferredWidth; }
        static bool LLMenuGL::* keepFixedSize() { return &MenuAccess::mKeepFixedSize; }
    };

    LLMenuBarGL* bar()
    {
        return gMenuBarView;
    }

    void publishKind(const char* kind, LLSD message = LLSD::emptyMap())
    {
        message["kind"] = kind;
        cf::uimodel::publish(CHANNEL, message);
    }

    // ---- items ----

    const char* kindOf(const LLMenuItemGL* item)
    {
        if (dynamic_cast<const LLMenuItemTearOffGL*>(item))     return "tearoff";
        if (dynamic_cast<const LLMenuItemSeparatorGL*>(item))   return "separator";
        if (dynamic_cast<const LLMenuItemBranchGL*>(item))      return "branch";
        if (dynamic_cast<const LLMenuItemCheckGL*>(item))       return "check";
        return "call";
    }

    // An item's name in its menu: its XUI name, "tearoff" for the tear-off item, "#<index>" when it has none or a
    // sibling has it already.
    std::vector<std::string> itemNames(LLMenuGL* menu)
    {
        std::vector<std::string> names;
        std::map<std::string, int> seen;
        int index = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            std::string name = dynamic_cast<LLMenuItemTearOffGL*>(item) ? std::string("tearoff") : item->getName();
            if (name.empty() || seen.count(name))
            {
                name = "#" + std::to_string(index);
            }
            seen[name] = 1;
            names.push_back(name);
            ++index;
        }
        return names;
    }

    std::string fontName(const LLFontGL* font)
    {
        if (!font)
        {
            return "SansSerifSmall";
        }
        // the descriptor's name already carries its size ("SansSerifSmall"); "Default" adds nothing
        std::string name = LLFontGL::nameFromFont(font);
        std::string size = LLFontGL::sizeFromFont(font);
        if (!size.empty() && size != "Default" && name.find(size) == std::string::npos)
        {
            name += size;
        }
        if (font->getFontDesc().getStyle() & LLFontGL::BOLD)
        {
            name += "Bold";
        }
        return name;
    }

    ItemState stateOf(LLMenuItemGL* item)
    {
        ItemState s;
        s.label = item->getLabel();
        // LLMenuItemGL::buildDrawLabel's mDrawAccelLabel (appendAcceleratorString)
        KEY key = item->*ItemAccess::acceleratorKey();
        MASK mask = item->*ItemAccess::acceleratorMask();
        s.accel = key != KEY_NONE ? LLKeyboard::stringFromAccelerator(mask, key) : std::string();
        s.visible = item->getVisible();
        s.enabled = item->getEnabled();
        if (dynamic_cast<LLMenuItemCheckGL*>(item))
        {
            s.checked = item->getValue().asBoolean();
        }
        s.unported = cf::menu::isRed(item);
        s.found = item->getHighlighted();
        return s;
    }

    void writeState(LLSD& out, const ItemState& s, bool check)
    {
        out["label"] = s.label;
        out["accel"] = s.accel;
        out["visible"] = s.visible;
        out["enabled"] = s.enabled;
        if (check)
        {
            out["checked"] = s.checked;
        }
        out["unported"] = s.unported;
        out["found"] = s.found;
    }

    std::string structureOf(LLMenuGL* menu)
    {
        std::string sig;
        std::vector<std::string> names = itemNames(menu);
        size_t i = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            sig += names[i++];
            sig += '\x1f';
            sig += kindOf(item);
            if (LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(item))
            {
                sig += std::to_string((uintptr_t)branch->getBranch());
            }
            sig += '\x1e';
        }
        return sig;
    }

    LLSD menuParams(LLMenuGL* menu)
    {
        LLSD m = LLSD::emptyMap();
        m["scrollable"] = menu->isScrollable();
        U32 max_items = menu->*MenuAccess::maxScrollableItems();
        if (max_items != U32_MAX)
        {
            m["max_scrollable_items"] = (S32)max_items;
        }
        U32 preferred = menu->*MenuAccess::preferredWidth();
        m["preferred_width"] = preferred == U32_MAX ? -1 : (S32)preferred;
        m["shortcut_pad"] = menu->getShortcutPad();
        m["keep_fixed_size"] = menu->*MenuAccess::keepFixedSize();
        m["can_tear_off"] = menu->getCanTearOff();
        return m;
    }

    LLSD describeItems(LLMenuGL* menu);

    LLSD describeItem(LLMenuItemGL* item, const std::string& name)
    {
        LLSD out = LLSD::emptyMap();
        const char* kind = kindOf(item);
        out["name"] = name;
        out["kind"] = kind;
        KEY jump = item->getJumpKey();
        out["jump"] = jump != KEY_NONE && jump > ' ' && jump < 0x7f ? std::string(1, (char)jump) : std::string();
        out["font"] = fontName(item->getFont());
        out["brief"] = item->isBriefItem();
        ItemState s = stateOf(item);
        writeState(out, s, strcmp(kind, "check") == 0);
        sStates[item] = s;
        if (LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(item))
        {
            if (LLMenuGL* menu = branch->getBranch())
            {
                out["menu"] = menuParams(menu);
                out["items"] = describeItems(menu);
            }
            else
            {
                out["items"] = LLSD::emptyArray();
            }
        }
        return out;
    }

    LLSD describeItems(LLMenuGL* menu)
    {
        LLSD items = LLSD::emptyArray();
        std::vector<std::string> names = itemNames(menu);
        size_t i = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            items.append(describeItem(item, names[i++]));
        }
        sStructure[menu] = structureOf(menu);
        return items;
    }

    // ---- paths ----

    // The item's path from the bar down, or empty when it is not under the bar.
    bool pathOf(LLMenuItemGL* item, LLSD& path)
    {
        std::vector<std::string> reversed;
        LLView* view = item;
        while (view)
        {
            LLMenuItemGL* it = dynamic_cast<LLMenuItemGL*>(view);
            LLMenuGL* menu = it ? dynamic_cast<LLMenuGL*>(it->getParent()) : nullptr;
            if (!it || !menu)
            {
                return false;
            }
            std::vector<std::string> names = itemNames(menu);
            size_t i = 0;
            for (LLMenuItemGL* sibling : *menu->getItems())
            {
                if (sibling == it)
                {
                    reversed.push_back(names[i]);
                    break;
                }
                ++i;
            }
            if (menu == bar())
            {
                path = LLSD::emptyArray();
                for (auto r = reversed.rbegin(); r != reversed.rend(); ++r)
                {
                    path.append(*r);
                }
                return true;
            }
            view = menu->getParentMenuItem();
        }
        return false;
    }

    LLMenuItemGL* itemAt(const LLSD& path)
    {
        LLMenuGL* menu = bar();
        LLMenuItemGL* found = nullptr;
        if (!menu || !path.isArray() || path.size() == 0)
        {
            return nullptr;
        }
        for (LLSD::array_const_iterator p = path.beginArray(); p != path.endArray(); ++p)
        {
            if (!menu)
            {
                return nullptr;
            }
            std::vector<std::string> names = itemNames(menu);
            found = nullptr;
            size_t i = 0;
            for (LLMenuItemGL* item : *menu->getItems())
            {
                if (names[i++] == p->asString())
                {
                    found = item;
                    break;
                }
            }
            if (!found)
            {
                return nullptr;
            }
            LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(found);
            menu = branch ? branch->getBranch() : nullptr;
        }
        return found;
    }

    LLMenuGL* menuAt(const LLSD& path)
    {
        LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(itemAt(path));
        return branch ? branch->getBranch() : nullptr;
    }

    // ---- publishing ----

    void publishTree()
    {
        LLMenuBarGL* menu_bar = bar();
        sTreeDirty = false;
        sStates.clear();
        sStructure.clear();
        sOpen.clear();
        sPublishedBar = menu_bar ? menu_bar->getHandle() : LLHandle<LLView>();
        if (!menu_bar)
        {
            return;
        }
        LLSD message = LLSD::emptyMap();
        message["items"] = describeItems(menu_bar);
        publishKind("tree", message);
    }

    // A menu's items were added or removed (LLVOAvatarSelf::buildMenus, LLMenuGL::empty...): the renderer replaces
    // that menu (port/cf_menubar_model.h "menu").
    void publishMenu(LLMenuGL* menu)
    {
        LLMenuItemGL* parent = dynamic_cast<LLMenuItemGL*>(menu->getParentMenuItem());
        LLSD path;
        if (!parent || !pathOf(parent, path))
        {
            return;
        }
        LLSD message = LLSD::emptyMap();
        message["path"] = path;
        message["menu"] = menuParams(menu);
        message["items"] = describeItems(menu);
        publishKind("menu", message);
    }

    // The menu's items' changes since last published.
    void diffItems(LLMenuGL* menu, LLSD& changes)
    {
        if (!menu)
        {
            return;
        }
        auto known = sStructure.find(menu);
        if (known == sStructure.end() || known->second != structureOf(menu))
        {
            if (menu == bar())
            {
                sTreeDirty = true;
            }
            else
            {
                publishMenu(menu);
            }
            return;
        }
        for (LLMenuItemGL* item : *menu->getItems())
        {
            ItemState now = stateOf(item);
            auto was = sStates.find(item);
            if (was != sStates.end() && was->second == now)
            {
                continue;
            }
            LLSD change = LLSD::emptyMap();
            LLSD path;
            if (!pathOf(item, path))
            {
                continue;
            }
            change["path"] = path;
            writeState(change, now, dynamic_cast<LLMenuItemCheckGL*>(item) != nullptr);
            changes.append(change);
            sStates[item] = now;
        }
    }

    void forgetDead(std::vector<LLHandle<LLView>>& menus)
    {
        menus.erase(std::remove_if(menus.begin(), menus.end(), [](const LLHandle<LLView>& h) { return h.isDead(); }),
                    menus.end());
    }

    bool contains(const std::vector<LLHandle<LLView>>& menus, LLView* menu)
    {
        for (const LLHandle<LLView>& h : menus)
        {
            if (h.get() == menu)
            {
                return true;
            }
        }
        return false;
    }

    void flush()
    {
        LLMenuBarGL* menu_bar = bar();
        if (!sOwns)
        {
            return;
        }
        if (!menu_bar)
        {
            if (!sPublishedBar.isDead() || sPublishedBar.get())
            {
                sPublishedBar = LLHandle<LLView>();
            }
            return;
        }
        if (sTreeDirty || sPublishedBar.get() != menu_bar)
        {
            publishTree();
        }

        // LLMenuGL::draw / LLMenuItemCallGL::draw: an open (or torn off) menu's items are evaluated every frame
        forgetDead(sOpen);
        forgetDead(sTornOff);
        LLSD changes = LLSD::emptyArray();
        diffItems(menu_bar, changes);
        for (const LLHandle<LLView>& h : sOpen)
        {
            if (LLMenuGL* menu = dynamic_cast<LLMenuGL*>(h.get()))
            {
                menu->buildDrawLabels();
                diffItems(menu, changes);
            }
        }
        for (const LLHandle<LLView>& h : sTornOff)
        {
            if (LLMenuGL* menu = dynamic_cast<LLMenuGL*>(h.get()); menu && !contains(sOpen, menu))
            {
                menu->buildDrawLabels();
                diffItems(menu, changes);
            }
        }
        if (sTreeDirty)
        {
            publishTree();
            changes = LLSD::emptyArray();
        }
        if (changes.size() > 0)
        {
            LLSD message = LLSD::emptyMap();
            message["changes"] = changes;
            publishKind("items", message);
        }

        // LLMenuBarGL::checkMenuTrigger (run by the muted bar's draw) highlights a bar menu in keyboard mode
        bool keyboard_mode = LLMenuGL::getKeyboardMode();
        if (keyboard_mode != sPublishedKeyboardMode)
        {
            sPublishedKeyboardMode = keyboard_mode;
            LLSD message = LLSD::emptyMap();
            message["on"] = keyboard_mode;
            publishKind("keyboard_mode", message);
        }
        LLMenuItemGL* highlighted = menu_bar->getHighlightedItem();
        if (highlighted != sPublishedHighlight.get())
        {
            sPublishedHighlight = highlighted ? highlighted->getHandle() : LLHandle<LLView>();
            LLSD message = LLSD::emptyMap();
            LLSD path = LLSD::emptyArray();
            if (highlighted)
            {
                pathOf(highlighted, path);
            }
            message["path"] = path;
            publishKind("highlight", message);
        }
    }

    // ---- renderer actions ----

    void onOpen(const LLSD& in)
    {
        LLMenuGL* menu = menuAt(in["path"]);
        if (!menu)
        {
            return;
        }
        // LLMenuItemBranchGL::openMenu -> LLMenuGL::arrange: the items' draw labels (enable / visible / check)
        menu->buildDrawLabels();
        if (!contains(sOpen, menu))
        {
            sOpen.push_back(menu->getHandle());
        }
        LLSD changes = LLSD::emptyArray();
        diffItems(menu, changes);
        if (changes.size() > 0)
        {
            LLSD message = LLSD::emptyMap();
            message["changes"] = changes;
            publishKind("items", message);
        }
    }

    void forgetMenu(std::vector<LLHandle<LLView>>& menus, LLMenuGL* menu)
    {
        // the menu and its submenus
        menus.erase(std::remove_if(menus.begin(), menus.end(),
                                   [menu](const LLHandle<LLView>& h)
                                   {
                                       for (LLView* v = h.get(); v; )
                                       {
                                           if (v == menu)
                                           {
                                               return true;
                                           }
                                           LLMenuGL* m = dynamic_cast<LLMenuGL*>(v);
                                           LLView* item = m ? m->getParentMenuItem() : nullptr;
                                           v = item ? item->getParent() : nullptr;
                                       }
                                       return false;
                                   }),
                    menus.end());
    }

    void onClose(const LLSD& in)
    {
        if (LLMenuGL* menu = menuAt(in["path"]))
        {
            forgetMenu(sOpen, menu);
        }
    }

    void clearBarHighlight()
    {
        if (LLMenuBarGL* menu_bar = bar())
        {
            if (menu_bar->getHighlightedItem())
            {
                menu_bar->clearHoverItem();
            }
        }
    }

    void onClick(const LLSD& in)
    {
        LLMenuItemGL* item = itemAt(in["path"]);
        if (!item || dynamic_cast<LLMenuItemBranchGL*>(item) || dynamic_cast<LLMenuItemSeparatorGL*>(item)
            || dynamic_cast<LLMenuItemTearOffGL*>(item))
        {
            return;
        }
        // llui commits only what it can reach: a visible, enabled item (re-evaluated, as its draw would have)
        item->buildDrawLabel();
        if (!item->getVisible() || !item->getEnabled())
        {
            return;
        }
        LLMenuGL* menu = item->getMenu();
        bool torn_off = menu && contains(sTornOff, menu);
        // LLMenuItemGL::handleMouseUp: mouse navigation mode, onCommit (which hides the open menus unless the item's
        // menu is torn off), the click sound
        LLMenuGL::setKeyboardMode(false);
        sPublishedKeyboardMode = false;
        if (!torn_off)
        {
            sOpen.clear();
            clearBarHighlight();
            if (LLMenuGL::sMenuContainer)
            {
                LLMenuGL::sMenuContainer->hideMenus();
            }
        }
        LLMenuHolderGL::setActivatedItem(item);
        item->onCommit();
        make_ui_sound("UISndClickRelease");
    }

    void onTornOff(const LLSD& in)
    {
        LLMenuGL* menu = menuAt(in["path"]);
        if (!menu)
        {
            return;
        }
        if (in["open"].asBoolean())
        {
            if (!contains(sTornOff, menu))
            {
                sTornOff.push_back(menu->getHandle());
            }
            menu->buildDrawLabels();
        }
        else
        {
            sTornOff.erase(std::remove_if(sTornOff.begin(), sTornOff.end(),
                                          [menu](const LLHandle<LLView>& h) { return h.get() == menu; }),
                           sTornOff.end());
        }
    }

    void onCopy(const LLSD& in)
    {
        // <FS:ND> LLMenuItemGL::handleKey: Ctrl+C copies the item's label and accelerator
        LLMenuItemGL* item = itemAt(in["path"]);
        if (!item || !LLView::getWindow())
        {
            return;
        }
        ItemState s = stateOf(item);
        std::string text = s.label;
        if (!s.accel.empty())
        {
            text += " " + s.accel;
        }
        LLView::getWindow()->copyTextToClipboard(utf8str_to_wstring(text));
    }

    void onKeyboardMode(const LLSD& in)
    {
        bool on = in["on"].asBoolean();
        LLMenuGL::setKeyboardMode(on);
        sPublishedKeyboardMode = on;
        if (!on)
        {
            // the renderer left keyboard navigation (Esc, a click elsewhere): llui's bar highlight goes with it
            clearBarHighlight();
            sPublishedHighlight = LLHandle<LLView>();
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["menubar"].asBoolean();
            sTreeDirty = true;
            sOpen.clear();
            sTornOff.clear();
            sPublishedHighlight = LLHandle<LLView>();
            sPublishedKeyboardMode = LLMenuGL::getKeyboardMode();
        }
        else if (!sOwns)                    return;
        else if (action == "open")          onOpen(in);
        else if (action == "close")         onClose(in);
        else if (action == "click")         onClick(in);
        else if (action == "torn_off")      onTornOff(in);
        else if (action == "copy")          onCopy(in);
        else if (action == "keyboard_mode") onKeyboardMode(in);
        else
        {
            LL_WARNS("UIModel") << "menubar: unknown action " << action << LL_ENDL;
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

bool rendererOwnsMenuBar()
{
    return sOwns;
}

LLView* makeBarParent(LLView* menu_bar_holder)
{
    // the bar stays visible and enabled, so its accelerators, the Alt trigger and its draw-time logic run as in
    // Firestorm; it draws muted and takes no mouse while the renderer owns it
    return cf::mirror::makeMutedParent(menu_bar_holder, "menu_bar_parent", [] { return sOwns; });
}

void hideMenus()
{
    if (sOwns && !sOpen.empty())
    {
        sOpen.clear();
        publishKind("close_all");
    }
}

void reset()
{
    if (sOwns)
    {
        publishKind("close_all");
    }
    sOwns = false;
    sTreeDirty = true;
    sPublishedBar = LLHandle<LLView>();
    sStates.clear();
    sStructure.clear();
    sOpen.clear();
    sTornOff.clear();
    sPublishedHighlight = LLHandle<LLView>();
    sPublishedKeyboardMode = false;
}
}
}
