/*
 * libcrystalfrost - the right-click menus as renderer-built UI (see cf_context_menu_model.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_context_menu_model.h"

#include "../client/cf_object_keys.h"
#include "cf_ui_model.h"
#include "seams/cf_menu_unported.h"

#include "llkeyboard.h"
#include "llmenugl.h"
#include "llsdserialize.h"
#include "llui.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerwindow.h"
#include "lltoolpie.h"
#include "piemenu.h"
#include "pieseparator.h"
#include "pieslice.h"

#include <cstdlib>
#include <map>
#include <sstream>
#include <vector>

namespace cf
{
namespace contextmenu
{
const std::string CHANNEL = "contextmenu";

namespace
{
    bool sOwns = false;
    bool sMenusDirty = true;
    std::string sPublishedStructure;
    bool sPublishedUsePie = false;

    LLHandle<LLView> sPublishedOpen;    // the root menu "opened" named
    std::string sPublishedState;        // its last "state" (notation)

    struct MenuRef
    {
        const char* name;
        LLContextMenu** list;
        PieMenu** pie;
    };

    const MenuRef kMenus[] = {
        { "menu_land", &gMenuLand, nullptr },
        { "menu_avatar_self", &gMenuAvatarSelf, nullptr },
        { "menu_avatar_other", &gMenuAvatarOther, nullptr },
        { "menu_attachment_self", &gMenuAttachmentSelf, nullptr },
        { "menu_attachment_other", &gMenuAttachmentOther, nullptr },
        { "menu_object", &gMenuObject, nullptr },
        { "menu_mute_particle", &gMenuMuteParticle, nullptr },
        { "menu_pie_land", nullptr, &gPieMenuLand },
        { "menu_pie_avatar_self", nullptr, &gPieMenuAvatarSelf },
        { "menu_pie_avatar_other", nullptr, &gPieMenuAvatarOther },
        { "menu_pie_attachment_self", nullptr, &gPieMenuAttachmentSelf },
        { "menu_pie_attachment_other", nullptr, &gPieMenuAttachmentOther },
        { "menu_pie_object", nullptr, &gPieMenuObject },
        { "menu_pie_mute_particle", nullptr, &gPieMenuMuteParticle },
    };

    LLMenuGL* rootOf(const MenuRef& m)
    {
        if (m.list && *m.list)
        {
            return *m.list;
        }
        if (m.pie && *m.pie)
        {
            return *m.pie;
        }
        return nullptr;
    }

    const MenuRef* refByName(const std::string& name)
    {
        for (const MenuRef& m : kMenus)
        {
            if (name == m.name)
            {
                return &m;
            }
        }
        return nullptr;
    }

    // The right-click root a list menu belongs to (itself, or the root its submenu opens from).
    const LLMenuGL* rootMenuOf(const LLView* view)
    {
        const LLMenuGL* menu = dynamic_cast<const LLMenuGL*>(view);
        int guard = 0;
        while (menu && guard++ < 32)
        {
            LLMenuItemGL* parent_item = menu->getParentMenuItem();
            if (!parent_item)
            {
                return menu;
            }
            menu = parent_item->getMenu();
        }
        return menu;
    }

    bool isRightClickRoot(const LLView* view)
    {
        for (const MenuRef& m : kMenus)
        {
            if (view && rootOf(m) == view)
            {
                return true;
            }
        }
        return false;
    }

    void publishKind(const char* kind, LLSD message = LLSD::emptyMap())
    {
        message["kind"] = kind;
        cf::uimodel::publish(CHANNEL, message);
    }

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    // ---- list menus (LLContextMenu): as cf_menubar_model.cpp describes the bar's ----

    struct ItemAccess : public LLMenuItemGL
    {
        static KEY LLMenuItemGL::* acceleratorKey() { return &ItemAccess::mAcceleratorKey; }
        static MASK LLMenuItemGL::* acceleratorMask() { return &ItemAccess::mAcceleratorMask; }
    };

    const char* kindOf(const LLMenuItemGL* item)
    {
        if (dynamic_cast<const LLMenuItemTearOffGL*>(item))     return "tearoff";
        if (dynamic_cast<const LLMenuItemSeparatorGL*>(item))   return "separator";
        if (dynamic_cast<const LLMenuItemBranchGL*>(item))      return "branch";
        if (dynamic_cast<const LLMenuItemCheckGL*>(item))       return "check";
        return "call";
    }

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

    void writeItemState(LLMenuItemGL* item, LLSD& out)
    {
        out["label"] = item->getLabel();
        KEY key = item->*ItemAccess::acceleratorKey();
        MASK mask = item->*ItemAccess::acceleratorMask();
        out["accel"] = key != KEY_NONE ? LLKeyboard::stringFromAccelerator(mask, key) : std::string();
        out["visible"] = item->getVisible();
        out["enabled"] = item->getEnabled();
        if (dynamic_cast<LLMenuItemCheckGL*>(item))
        {
            out["checked"] = item->getValue().asBoolean();
        }
        out["unported"] = cf::menu::isRed(item);
    }

    LLSD describeListItems(LLMenuGL* menu, int depth = 0)
    {
        LLSD items = LLSD::emptyArray();
        if (!menu || depth > 16)
        {
            return items;
        }
        std::vector<std::string> names = itemNames(menu);
        size_t i = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            LLSD out = LLSD::emptyMap();
            const char* kind = kindOf(item);
            out["name"] = names[i++];
            out["kind"] = kind;
            KEY jump = item->getJumpKey();
            out["jump"] = jump != KEY_NONE && jump > ' ' && jump < 0x7f ? std::string(1, (char)jump) : std::string();
            out["font"] = fontName(item->getFont());
            out["brief"] = item->isBriefItem();
            writeItemState(item, out);
            if (LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(item))
            {
                LLMenuGL* sub = branch->getBranch();
                LLSD params = LLSD::emptyMap();
                if (sub)
                {
                    params["scrollable"] = sub->isScrollable();
                    params["shortcut_pad"] = sub->getShortcutPad();
                    params["can_tear_off"] = false;
                }
                out["menu"] = params;
                out["items"] = describeListItems(sub, depth + 1);
            }
            items.append(out);
        }
        return items;
    }

    // Every item's state, submenus included (LLMenuGL::buildDrawLabels: their enable / visible / check callbacks).
    void listState(LLMenuGL* menu, LLSD& path, LLSD& out, int depth = 0)
    {
        if (!menu || depth > 16)
        {
            return;
        }
        menu->buildDrawLabels();
        std::vector<std::string> names = itemNames(menu);
        size_t i = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            LLSD item_path = path;
            item_path.append(names[i++]);
            LLSD s = LLSD::emptyMap();
            s["path"] = item_path;
            writeItemState(item, s);
            out.append(s);
            if (LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(item))
            {
                listState(branch->getBranch(), item_path, out, depth + 1);
            }
        }
    }

    LLMenuItemGL* listItemAt(LLMenuGL* root, const LLSD& path)
    {
        LLMenuGL* menu = root;
        LLMenuItemGL* found = nullptr;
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

    // ---- pie menus ----

    std::vector<std::string> sliceNames(const PieMenu::slice_list_t& slices)
    {
        std::vector<std::string> names;
        std::map<std::string, int> seen;
        int index = 0;
        for (LLView* v : slices)
        {
            std::string name = v ? v->getName() : std::string();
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

    LLSD describePieItems(PieMenu* pie, int depth = 0)
    {
        LLSD items = LLSD::emptyArray();
        if (!pie || depth > 16)
        {
            return items;
        }
        std::vector<std::string> names = sliceNames(pie->mMySlices);
        size_t i = 0;
        for (LLView* v : pie->mMySlices)
        {
            LLSD out = LLSD::emptyMap();
            out["name"] = names[i++];
            if (PieSlice* slice = dynamic_cast<PieSlice*>(v))
            {
                out["kind"] = "slice";
                out["label"] = slice->getLabel();
            }
            else if (PieMenu* sub = dynamic_cast<PieMenu*>(v))
            {
                out["kind"] = "pie";
                out["label"] = sub->getLabel();
                out["items"] = describePieItems(sub, depth + 1);
            }
            else
            {
                out["kind"] = "separator";
            }
            items.append(out);
        }
        return items;
    }

    // PieMenu::draw's choice of what each of the eight slots shows, verbatim but for the drawing: a slice's
    // visibility (pie slices never really disappear: an invisible one is disabled and unlabelled), the autohide
    // chains (the first visible and enabled slice of a chain takes the slot), a slice's enabled state.
    LLSD pieSlots(PieMenu::slice_list_t& slices, const LLSD& level_path)
    {
        LLSD slots = LLSD::emptyArray();
        std::vector<std::string> names = sliceNames(slices);
        PieMenu::slice_list_t::iterator cur_item_iter{ slices.begin() };
        S32 num{ 0 };
        bool wasAutohide{ false };
        do
        {
            LLSD slot;  // undefined: an empty slot
            if (cur_item_iter != slices.end())
            {
                const size_t index = cur_item_iter - slices.begin();
                LLView* item = (*cur_item_iter);
                cur_item_iter++;

                auto checkAutohide = [&](PieAutohide* autohideSlice)
                    {
                        if (autohideSlice->getStartAutohide())
                        {
                            wasAutohide = false;
                        }
                        if (autohideSlice->getAutohide())
                        {
                            if (wasAutohide)
                            {
                                return true;
                            }
                            if (cur_item_iter == slices.end())
                            {
                                return false;
                            }
                            LLView* lookAhead = (*cur_item_iter);
                            if (PieSlice* lookSlice = dynamic_cast<PieSlice*>(lookAhead))
                            {
                                if (lookSlice->getAutohide() && !lookSlice->getStartAutohide())
                                {
                                    lookSlice->updateEnabled();
                                    lookSlice->updateVisible();
                                    if (lookSlice->getVisible() && lookSlice->getEnabled())
                                    {
                                        return true;
                                    }
                                    wasAutohide = true;
                                }
                            }
                            else if (PieMenu* lookMenu = dynamic_cast<PieMenu*>(lookAhead))
                            {
                                if (lookMenu->getAutohide() && !lookMenu->getStartAutohide())
                                {
                                    if (lookMenu->getEnabled())
                                    {
                                        return true;
                                    }
                                    wasAutohide = true;
                                }
                            }
                        }
                        else
                        {
                            wasAutohide = false;
                        }
                        return false;
                    };

                LLSD path = level_path;
                path.append(names[index]);
                if (PieSlice* currentSlice = dynamic_cast<PieSlice*>(item))
                {
                    std::string label = currentSlice->getLabel();
                    currentSlice->updateVisible();
                    bool slice_visible = currentSlice->getVisible();
                    currentSlice->setEnabled(slice_visible);
                    if (!slice_visible)
                    {
                        label = "";
                    }
                    if (checkAutohide(currentSlice))
                    {
                        continue;   // as PieMenu::draw: the slot goes to the next item
                    }
                    currentSlice->updateEnabled();
                    slot = LLSD::emptyMap();
                    slot["path"] = path;
                    slot["kind"] = "slice";
                    slot["label"] = label;
                    slot["enabled"] = currentSlice->getEnabled();
                    slot["unported"] = cf::menu::isRed(currentSlice);
                }
                else if (PieMenu* currentSubmenu = dynamic_cast<PieMenu*>(item))
                {
                    if (checkAutohide(currentSubmenu))
                    {
                        continue;
                    }
                    slot = LLSD::emptyMap();
                    slot["path"] = path;
                    slot["kind"] = "pie";
                    slot["label"] = currentSubmenu->getLabel();
                    slot["enabled"] = currentSubmenu->getEnabled();
                    slot["unported"] = false;
                }
                else
                {
                    slot = LLSD::emptyMap();
                    slot["path"] = path;
                    slot["kind"] = "separator";
                    slot["label"] = "";
                    slot["enabled"] = false;
                    slot["unported"] = false;
                }
            }
            slots.append(slot);
            num++;
        }
        while (num < PIE_MAX_SLICES);
        return slots;
    }

    void pieLevels(PieMenu* pie, const LLSD& path, LLSD& levels, int depth = 0)
    {
        if (!pie || depth > 16)
        {
            return;
        }
        LLSD level = LLSD::emptyMap();
        level["path"] = path;
        level["slots"] = pieSlots(pie->mMySlices, path);
        levels.append(level);
        std::vector<std::string> names = sliceNames(pie->mMySlices);
        size_t i = 0;
        for (LLView* v : pie->mMySlices)
        {
            const std::string& name = names[i++];
            if (PieMenu* sub = dynamic_cast<PieMenu*>(v))
            {
                LLSD sub_path = path;
                sub_path.append(name);
                pieLevels(sub, sub_path, levels, depth + 1);
            }
        }
    }

    LLView* pieItemAt(PieMenu* root, const LLSD& path)
    {
        PieMenu* pie = root;
        LLView* found = nullptr;
        for (LLSD::array_const_iterator p = path.beginArray(); p != path.endArray(); ++p)
        {
            if (!pie)
            {
                return nullptr;
            }
            std::vector<std::string> names = sliceNames(pie->mMySlices);
            found = nullptr;
            for (size_t i = 0; i < names.size(); ++i)
            {
                if (names[i] == p->asString())
                {
                    found = pie->mMySlices[i];
                    break;
                }
            }
            if (!found)
            {
                return nullptr;
            }
            pie = dynamic_cast<PieMenu*>(found);
        }
        return found;
    }

    // ---- publishing ----

    void publishMenus()
    {
        LLSD menus = LLSD::emptyMap();
        for (const MenuRef& m : kMenus)
        {
            LLSD entry = LLSD::emptyMap();
            if (m.list && *m.list)
            {
                entry["pie"] = false;
                entry["items"] = describeListItems(*m.list);
            }
            else if (m.pie && *m.pie)
            {
                entry["pie"] = true;
                entry["items"] = describePieItems(*m.pie);
            }
            else
            {
                continue;
            }
            menus[m.name] = entry;
        }
        // structure only (labels and states change; the renderer gets those with "state")
        const std::string structure = notation(menus);
        sMenusDirty = false;
        if (structure == sPublishedStructure)
        {
            return;
        }
        sPublishedStructure = structure;
        LLSD message = LLSD::emptyMap();
        message["menus"] = menus;
        message["use_pie"] = gSavedSettings.getBOOL("UsePieMenu");
        publishKind("menus", message);
    }

    const MenuRef* visibleMenu()
    {
        for (const MenuRef& m : kMenus)
        {
            LLMenuGL* root = rootOf(m);
            if (root && root->getVisible())
            {
                return &m;
            }
        }
        return nullptr;
    }

    void flush()
    {
        if (!sOwns || !gMenuHolder)
        {
            return;
        }
        if (sMenusDirty)
        {
            publishMenus();
        }
        const bool use_pie = gSavedSettings.getBOOL("UsePieMenu");
        if (use_pie != sPublishedUsePie)
        {
            sPublishedUsePie = use_pie;
            LLSD message = LLSD::emptyMap();
            message["on"] = use_pie;
            publishKind("use_pie", message);
        }

        const MenuRef* open = visibleMenu();
        LLMenuGL* root = open ? rootOf(*open) : nullptr;
        if (root != sPublishedOpen.get())
        {
            if (!root)
            {
                sPublishedOpen = LLHandle<LLView>();
                sPublishedState.clear();
                publishKind("closed");
                return;
            }
            sPublishedOpen = root->getHandle();
            sPublishedState.clear();
            LLRect screen = root->calcScreenRect();
            LLSD message = LLSD::emptyMap();
            message["menu"] = open->name;
            message["pie"] = open->pie != nullptr;
            message["x"] = open->pie ? screen.getCenterX() : screen.mLeft;
            message["y"] = open->pie ? screen.getCenterY() : screen.mTop;
            publishKind("opened", message);
        }
        if (!root)
        {
            return;
        }
        LLSD state = LLSD::emptyMap();
        state["menu"] = open->name;
        if (open->pie)
        {
            LLSD levels = LLSD::emptyArray();
            pieLevels(*open->pie, LLSD::emptyArray(), levels);
            state["levels"] = levels;
        }
        else
        {
            LLSD items = LLSD::emptyArray();
            LLSD path = LLSD::emptyArray();
            listState(root, path, items);
            state["items"] = items;
        }
        const std::string sig = notation(state);
        if (sig != sPublishedState)
        {
            sPublishedState = sig;
            publishKind("state", state);
        }
    }

    // ---- renderer actions ----

    LLViewerObject* objectByKey(uint64_t key)
    {
        if (key == 0)
        {
            return nullptr;
        }
        for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
        {
            LLViewerObject* object = gObjectList.getObject(i);
            if (object && !object->isDead() && cf::objectKey(object) == key)
            {
                return object;
            }
        }
        return nullptr;
    }

    void onOpen(const LLSD& in)
    {
        if (!gViewerWindow)
        {
            return;
        }
        // LLToolPie::handleRightMouseDown, with the renderer's pick in place of pickImmediate
        LLToolPie* tool = LLToolPie::getInstance();
        LLPickInfo& pick = tool->getPick();
        pick = LLPickInfo();
        pick.mMousePt = LLCoordGL(in["x"].asInteger(), in["y"].asInteger());
        pick.mPickPt = pick.mMousePt;
        pick.mKeyMask = (MASK)in["mask"].asInteger();
        pick.mPosGlobal = LLVector3d(in["pos"][0].asReal(), in["pos"][1].asReal(), in["pos"][2].asReal());
        pick.mObjectFace = in.has("face") ? in["face"].asInteger() : -1;
        // object_key comes as a decimal string (64 bits do not survive a JSON number)
        const std::string key_text = in["object_key"].asString();
        const uint64_t key = key_text.empty() ? 0 : std::strtoull(key_text.c_str(), nullptr, 10);
        LLViewerObject* object = objectByKey(key);
        if (object)
        {
            pick.mPickType = LLPickInfo::PICK_OBJECT;
            pick.mObjectID = object->getID();
            pick.mObjectOffset = LLVector3(pick.mPosGlobal - object->getPositionGlobal());
        }
        else if (in["land"].asBoolean())
        {
            pick.mPickType = LLPickInfo::PICK_LAND;
        }
        else
        {
            pick.mPickType = LLPickInfo::PICK_INVALID;
        }
        pick.mPickTransparent = gSavedSettings.getBOOL("FSEnableRightclickOnTransparentObjects");
        pick.mPickRigged = true;
        pick.mPickParticle = true;
        pick.mPickUnselectable = true;
        tool->cfRightClickPick();
    }

    void onClick(const LLSD& in)
    {
        const MenuRef* m = refByName(in["menu"].asString());
        if (!m)
        {
            return;
        }
        if (m->pie && *m->pie)
        {
            LLView* view = pieItemAt(*m->pie, in["path"]);
            PieSlice* slice = dynamic_cast<PieSlice*>(view);
            if (!slice)
            {
                return;
            }
            // PieMenu::handleMouseButtonUp: only what the pie offers (visible and enabled), then the pie goes
            slice->updateVisible();
            slice->updateEnabled();
            if (!slice->getVisible() || !slice->getEnabled())
            {
                return;
            }
            make_ui_sound("UISndClickRelease");
            slice->onCommit();
            (*m->pie)->setVisible(false);
            return;
        }
        if (m->list && *m->list)
        {
            LLMenuItemGL* item = listItemAt(*m->list, in["path"]);
            if (!item || dynamic_cast<LLMenuItemBranchGL*>(item) || dynamic_cast<LLMenuItemSeparatorGL*>(item)
                || dynamic_cast<LLMenuItemTearOffGL*>(item))
            {
                return;
            }
            item->buildDrawLabel();
            if (!item->getVisible() || !item->getEnabled())
            {
                return;
            }
            // LLMenuItemGL::handleMouseUp: mouse navigation mode, onCommit (which hides the menus), the click sound
            LLMenuGL::setKeyboardMode(false);
            LLMenuHolderGL::setActivatedItem(item);
            item->onCommit();
            make_ui_sound("UISndClickRelease");
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            sMenusDirty = true;
            sPublishedStructure.clear();
            sPublishedUsePie = !gSavedSettings.getBOOL("UsePieMenu");
            sPublishedOpen = LLHandle<LLView>();
            sPublishedState.clear();
            return;
        }
        if (!sOwns)
        {
            return;
        }
        if (action == "open")
        {
            onOpen(in);
        }
        else if (action == "click")
        {
            onClick(in);
        }
        else if (action == "close")
        {
            if (gMenuHolder)
            {
                gMenuHolder->hideMenus();
            }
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

bool rendererDraws(const LLView* view)
{
    if (!sOwns || !view)
    {
        return false;
    }
    if (isRightClickRoot(view))
    {
        return true;
    }
    if (dynamic_cast<const PieMenu*>(view))
    {
        return false;   // sub-pies are slices of their pie, never shown apart
    }
    const LLMenuGL* root = rootMenuOf(view);
    return root && root != view && isRightClickRoot(root);
}

void reset()
{
    if (sOwns && sPublishedOpen.get())
    {
        publishKind("closed");
    }
    sOwns = false;
    sMenusDirty = true;
    sPublishedStructure.clear();
    sPublishedOpen = LLHandle<LLView>();
    sPublishedState.clear();
}
}
}
