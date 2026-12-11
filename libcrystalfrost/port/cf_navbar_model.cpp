/*
 * libcrystalfrost - the navigation bar's model: the channel "navbar" (port/cf_navbar_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_navbar_model.h"

#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llbutton.h"
#include "llcombobox.h"
#include "llfavoritesbar.h"
#include "llfocusmgr.h"
#include "llfontgl.h"
#include "llkeyboard.h"
#include "lllineeditor.h"
#include "lllocationinputctrl.h"
#include "llmenugl.h"
#include "llnavigationbar.h"
#include "llsdserialize.h"
#include "llscrolllistctrl.h"
#include "llscrolllistitem.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"

#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace cf
{
namespace navbar
{
const std::string CHANNEL = "navbar";

namespace
{
    bool sOwns = false;
    LLHandle<LLView> sPanel;                    // main_view's "navigation_bar"
    cf::mirror::ViewMirror sMirror;             // the bar's widgets
    cf::mirror::ViewMirror sLocationMirror;     // the location field's own parts
    cf::mirror::ViewMirror sSearchMirror;       // the search field's own parts
    LLSD sLast;                                 // the extras as last published

    // llui is compiled unmodified and keeps these protected; a pointer to member named through a derived class
    // reaches them (the classes are never instantiated).
    struct EditorAccess : public LLLineEditor
    {
        static std::string LLLineEditor::* prevText() { return &EditorAccess::mPrevText; }
    };
    struct KeyboardAccess : public LLKeyboard
    {
        static KEY LLKeyboard::* currentKey() { return &KeyboardAccess::mCurTranslatedKey; }
    };
    struct MenuAccess : public LLMenuGL
    {
        static U32 LLMenuGL::* maxScrollableItems() { return &MenuAccess::mMaxScrollableItems; }
        static U32 LLMenuGL::* preferredWidth() { return &MenuAccess::mPreferredWidth; }
    };

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    LLView* panel()
    {
        return sPanel.get();
    }

    LLComboBox* combo(const std::string& name)
    {
        LLView* root = panel();
        if (!root || (name != "location_combo" && name != "search_combo_box"))
        {
            return nullptr;
        }
        return root->findChild<LLComboBox>(name);
    }

    // A combo box's text entry (LLComboBox::mTextEntry: its line editor child).
    LLLineEditor* editorOf(LLComboBox* box)
    {
        if (!box)
        {
            return nullptr;
        }
        for (LLView* child : *box->getChildList())
        {
            if (LLLineEditor* editor = dynamic_cast<LLLineEditor*>(child))
            {
                return editor;
            }
        }
        return nullptr;
    }

    LLScrollListCtrl* listOf(LLComboBox* box)
    {
        return box ? box->findChild<LLScrollListCtrl>("ComboBox", false) : nullptr;
    }

    cf::mirror::ViewMirror& mirrorOf(const std::string& combo_name)
    {
        return combo_name == "location_combo" ? sLocationMirror : sSearchMirror;
    }

    LLFavoritesBarCtrl* favorites()
    {
        LLView* root = panel();
        return root ? root->findChild<LLFavoritesBarCtrl>("favorite") : nullptr;
    }

    // ---- the menus the bar opens (llui keeps them; the renderer draws them) ----

    struct Popup
    {
        int              id = 0;
        LLHandle<LLView> menu;
        std::string      published;     // the items as last published (notation)
        bool             hidden = false; // hidden for llui's draw (beforeDraw)
    };
    std::vector<Popup> sPopups;
    int sNextPopup = 1;

    LLView* menuHolder()
    {
        return LLMenuGL::sMenuContainer;
    }

    std::set<LLView*> visibleMenus()
    {
        std::set<LLView*> out;
        if (LLView* holder = menuHolder())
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
        return name;
    }

    // What the items run that is not ported yet: drawn red, their tooltip says so.
    const char* unportedReason(const LLMenuItemGL* item)
    {
        const std::string& name = item->getName();
        if (name == "Landmark Open")        return "the place details window";        // Favorites.DoToSelected "about"
        if (name == "create_pick")          return "the places window (picks)";       // "create_pick"
        if (name == "open_my_landmarks")    return "the places window (landmarks)";
        if (name == "Landmark")             return "the landmark windows";            // Navbar.Action "landmark"
        return nullptr;
    }

    LLSD itemsOf(LLMenuGL* menu)
    {
        LLSD items = LLSD::emptyArray();
        S32 index = 0;
        for (LLMenuItemGL* item : *menu->getItems())
        {
            LLSD i = LLSD::emptyMap();
            i["index"] = index++;
            i["name"] = item->getName();
            if (dynamic_cast<LLMenuItemSeparatorGL*>(item))
            {
                i["kind"] = "separator";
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
            i["font"] = fontName(item->getFont());
            i["enabled"] = item->getEnabled();
            i["visible"] = item->getVisible();
            i["checked"] = (bool)item->getValue().asBoolean();
            const char* reason = unportedReason(item);
            i["unported"] = reason ? std::string(reason) : std::string();
            items.append(i);
        }
        return items;
    }

    void publishPopup(Popup& p, LLMenuGL* menu)
    {
        LLSD m = LLSD::emptyMap();
        m["kind"] = "popup";
        m["id"] = p.id;
        LLSD items = itemsOf(menu);
        p.published = notation(items);
        m["items"] = items;
        LLRect screen = menu->calcScreenRect();
        m["left"] = screen.mLeft;
        m["top"] = screen.mTop;
        m["scrollable"] = menu->isScrollable();
        U32 max_items = menu->*MenuAccess::maxScrollableItems();
        U32 preferred = menu->*MenuAccess::preferredWidth();
        m["max_scrollable_items"] = (S32)llmin(max_items, (U32)S32_MAX);
        m["preferred_width"] = preferred == U32_MAX ? -1 : (S32)preferred;
        cf::uimodel::publish(CHANNEL, m);
    }

    // The menus an action of the bar's opened (LLMenuGL::showPopup made them visible in the menu holder).
    void adoptNewMenus(const std::set<LLView*>& before)
    {
        for (LLView* view : visibleMenus())
        {
            if (before.count(view))
            {
                continue;
            }
            bool known = false;
            for (const Popup& p : sPopups)
            {
                known = known || p.menu.get() == view;
            }
            if (known)
            {
                continue;
            }
            Popup p;
            p.id = sNextPopup++;
            p.menu = view->getHandle();
            sPopups.push_back(p);
            publishPopup(sPopups.back(), static_cast<LLMenuGL*>(view));
        }
    }

    Popup* findPopup(S32 id)
    {
        for (Popup& p : sPopups)
        {
            if (p.id == id)
            {
                return &p;
            }
        }
        return nullptr;
    }

    // ---- extras ----

    void publishState(bool all)
    {
        LLView* root = panel();
        if (!root)
        {
            return;
        }
        if (sMirror.root() != root)
        {
            sMirror.setRoot(root);
            sLast = LLSD();
        }
        LLComboBox* location = combo("location_combo");
        LLComboBox* search = combo("search_combo_box");
        if (location && sLocationMirror.root() != location)
        {
            sLocationMirror.setRoot(location);
        }
        if (search && sSearchMirror.root() != search)
        {
            sSearchMirror.setRoot(search);
        }
        if (all)
        {
            sMirror.invalidate();
            sLocationMirror.invalidate();
            sSearchMirror.invalidate();
            sLast = LLSD();
        }

        LLSD message = LLSD::emptyMap();
        LLSD widgets = sMirror.changedWidgets();
        // the layout stacks' resize bars are the renderer's layout; the favorites bar's children (its landmark buttons,
        // the chevron, the label) too (LLFavoritesBarCtrl::updateButtons from "favorites")
        widgets.erase("resize");
        if (LLFavoritesBarCtrl* fav = favorites())
        {
            for (LLView* child : *fav->getChildList())
            {
                widgets.erase(child->getName());
            }
        }
        for (cf::mirror::ViewMirror* sub : { &sLocationMirror, &sSearchMirror })
        {
            LLSD w = sub->changedWidgets();
            for (LLSD::map_const_iterator it = w.beginMap(); it != w.endMap(); ++it)
            {
                // the combo boxes' lists are both "ComboBox"; their rows go with the combo boxes
                if (it->first != "ComboBox" && it->first != "Scrollbar" && it->first != "comment_text")
                {
                    widgets[it->first] = it->second;
                }
            }
        }
        bool any = widgets.size() > 0;
        message["widgets"] = widgets;

        LLSD extras = LLSD::emptyMap();
        if (LLFavoritesBarCtrl* fav = favorites())
        {
            LLSD items = LLSD::emptyArray();
            for (const LLPointer<LLViewerInventoryItem>& item : fav->fsItems())
            {
                if (item.notNull())
                {
                    LLSD i = LLSD::emptyMap();
                    i["id"] = item->getUUID();
                    i["name"] = item->getName();
                    items.append(i);
                }
            }
            extras["favorites"] = items;
        }
        if (location)
        {
            LLSD tips = LLSD::emptyArray();
            for (LLScrollListItem* item : location->getAllData())
            {
                LLSD value = item ? item->getValue() : LLSD();
                tips.append(value.has("tooltip") ? value["tooltip"].asString() : std::string());
            }
            extras["location_tooltips"] = tips;
        }
        LLSD lists = LLSD::emptyMap();
        LLSD selection = LLSD::emptyMap();
        for (LLComboBox* box : { location, search })
        {
            if (!box)
            {
                continue;
            }
            LLScrollListCtrl* list = listOf(box);
            lists[box->getName()] = list && list->getVisible();
            if (LLLineEditor* editor = editorOf(box))
            {
                S32 start = 0, length = 0;
                editor->getSelectionRange(&start, &length);
                LLSD range = LLSD::emptyArray();
                if (length > 0)
                {
                    range.append(start);
                    range.append(start + length);
                }
                else
                {
                    range.append(editor->getCursor());
                    range.append(editor->getCursor());
                }
                selection[editor->getName()] = range;
            }
        }
        extras["lists"] = lists;
        extras["selection"] = selection;
        extras["show_parcel_properties"] = gSavedSettings.getBOOL("NavBarShowParcelProperties");
        // the bar itself (initWorldUI shows it; mouselook hides it: LLAgent::changeCameraToMouselook)
        extras["visible"] = root->getVisible();

        for (LLSD::map_const_iterator it = extras.beginMap(); it != extras.endMap(); ++it)
        {
            std::string now = notation(it->second);
            if (!sLast.has(it->first) || sLast[it->first].asString() != now)
            {
                sLast[it->first] = now;
                message[it->first] = it->second;
                any = true;
            }
        }
        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(CHANNEL, message);
        }
    }

    void flushPopups()
    {
        for (auto it = sPopups.begin(); it != sPopups.end();)
        {
            LLMenuGL* menu = dynamic_cast<LLMenuGL*>(it->menu.get());
            if (!menu || menu->isDead() || !menu->getVisible())
            {
                LLSD m = LLSD::emptyMap();
                m["kind"] = "popup_close";
                m["id"] = it->id;
                cf::uimodel::publish(CHANNEL, m);
                it = sPopups.erase(it);
                continue;
            }
            // what llui's draw evaluates every frame while the menu shows (LLMenuItemGL::buildDrawLabel)
            menu->buildDrawLabels();
            LLSD items = itemsOf(menu);
            std::string now = notation(items);
            if (now != it->published)
            {
                it->published = now;
                LLSD m = LLSD::emptyMap();
                m["kind"] = "popup_items";
                m["id"] = it->id;
                m["items"] = items;
                cf::uimodel::publish(CHANNEL, m);
            }
            ++it;
        }
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        publishState(false);
        flushPopups();
    }

    // ---- input ----

    KEY keyOf(const std::string& key)
    {
        if (key == "backspace") return KEY_BACKSPACE;
        if (key == "delete")    return KEY_DELETE;
        if (key == "left")      return KEY_LEFT;
        if (key == "right")     return KEY_RIGHT;
        if (key == "home")      return KEY_HOME;
        if (key == "end")       return KEY_END;
        if (key == "up")        return KEY_UP;
        if (key == "down")      return KEY_DOWN;
        if (key == "paste")     return 'V';
        return 0;   // a typed character
    }

    // The editor's text as the user typed it: setText resets the editor's dirty state (mPrevText), typing does not.
    void setTypedText(LLLineEditor* editor, const std::string& text, S32 cursor)
    {
        std::string prev = editor->*EditorAccess::prevText();
        editor->setText(text);
        editor->*EditorAccess::prevText() = prev;
        editor->setCursor(llclamp(cursor, 0, editor->getLength()));
    }

    void focusEditor(LLLineEditor* editor)
    {
        if (!editor->hasFocus())
        {
            editor->setFocus(true);
        }
    }

    bool pointAction(const LLSD& in)
    {
        // "mouse" at a point
        const std::string name = in["name"].asString();
        LLView* view = sMirror.find(name);
        if (!view) view = sLocationMirror.find(name);
        if (!view) view = sSearchMirror.find(name);
        if (!view)
        {
            return true;
        }
        const S32 x = in.has("x") ? in["x"].asInteger() : view->getRect().getWidth() / 2;
        const S32 y = in.has("y") ? in["y"].asInteger() : view->getRect().getHeight() / 2;
        const std::string event = in["event"].asString();
        if (name == "favorite" && event == "right_down")
        {
            // LLFavoritesBarCtrl::handleRightMouseDown on the bar itself: the renderer hit-tested its own landmark
            // buttons first (childrenHandleRightMouseDown), so only the bar's empty space comes here
            if (!gMenuHolder->hasVisibleMenu())
            {
                show_navbar_context_menu(view, x, y);
            }
            return true;
        }
        if (event == "down")            view->handleMouseDown(x, y, MASK_NONE);
        else if (event == "up")         view->handleMouseUp(x, y, MASK_NONE);
        else if (event == "right_down") view->handleRightMouseDown(x, y, MASK_NONE);
        else if (event == "right_up")   view->handleRightMouseUp(x, y, MASK_NONE);
        else if (event == "double")     view->handleDoubleClick(x, y, MASK_NONE);
        else if (event == "enter")      view->onMouseEnter(x, y, MASK_NONE);
        else if (event == "leave")      view->onMouseLeave(x, y, MASK_NONE);
        return true;
    }

    void comboAction(const std::string& action, const LLSD& in)
    {
        const std::string name = in["name"].asString();
        LLComboBox* box = combo(name);
        LLLineEditor* editor = editorOf(box);
        if (!box || !editor)
        {
            return;
        }
        if (action == "combo_edit")
        {
            focusEditor(editor);
            setTypedText(editor, in["text"].asString(), in["cursor"].asInteger());
            mirrorOf(name).noteEditorText(editor->getName(), editor->getText());
            // LLLineEditor's keystroke callback, with the key that made the change (LLComboBox::onTextEntry reads
            // it: no auto-completion after a backspace or delete)
            KEY& current = gKeyboard->*KeyboardAccess::currentKey();
            KEY was = current;
            current = keyOf(in["key"].asString());
            editor->onKeystroke();
            current = was;
        }
        else if (action == "combo_enter")
        {
            focusEditor(editor);
            setTypedText(editor, in["text"].asString(), in["cursor"].asInteger());
            mirrorOf(name).noteEditorText(editor->getName(), editor->getText());
            // Return in the editor: LLLineEditor, then its parents (LLComboBox::handleKeyHere, LLPanel's commit of
            // the focused text input)
            editor->handleKey(KEY_RETURN, MASK_NONE, false);
        }
        else if (action == "combo_open")
        {
            // a click on the combo box's drop-down button: its mouse down (LLComboBox::onButtonMouseDown shows the
            // list, or hides it) and the mouse up that ends it (the list's: it releases the mouse capture)
            LLView* button = nullptr;
            for (LLView* child : *box->getChildList())
            {
                if (dynamic_cast<LLButton*>(child))
                {
                    button = child;
                }
            }
            if (button && button->getVisible() && button->getEnabled())
            {
                button->handleMouseDown(button->getRect().getWidth() / 2, button->getRect().getHeight() / 2, MASK_NONE);
                LLMouseHandler* capture = gFocusMgr.getMouseCapture();
                LLView* captured = dynamic_cast<LLView*>(capture);
                if (captured && (captured == box || captured->hasAncestor(box)))
                {
                    gFocusMgr.setMouseCapture(NULL);
                }
            }
        }
        else if (action == "combo_select")
        {
            if (box->setCurrentByIndex(in["index"].asInteger()))
            {
                box->onItemSelected(LLSD());
            }
        }
        else if (action == "combo_hide")
        {
            box->hideList();
        }
        else if (action == "combo_blur")
        {
            if (gFocusMgr.childHasKeyboardFocus(box))
            {
                gFocusMgr.setKeyboardFocus(NULL);
            }
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["navbar"].asBoolean();
            if (sOwns)
            {
                publishState(true);
            }
            return;
        }
        if (!sOwns || !panel())
        {
            return;
        }
        // the menus open before the action: the ones it opens are the renderer's to draw
        const std::set<LLView*> before = visibleMenus();

        if (action == "mouse" && (in.has("x") || in["name"].asString() == "favorite"))
        {
            pointAction(in);
        }
        else if (action == "button" || action == "mouse" || action == "commit" || action == "edit")
        {
            const std::string name = in["name"].asString();
            if (sMirror.find(name))                 sMirror.handleAction(in);
            else if (sLocationMirror.find(name))    sLocationMirror.handleAction(in);
            else if (sSearchMirror.find(name))      sSearchMirror.handleAction(in);
        }
        else if (action == "pull")
        {
            LLUICtrl* button = panel()->findChild<LLUICtrl>(in["name"].asString());
            if (button && LLNavigationBar::instanceExists())
            {
                LLNavigationBar::instance().fsShowTeleportHistoryMenu(button);
            }
        }
        else if (action.rfind("combo_", 0) == 0)
        {
            comboAction(action, in);
        }
        else if (action == "favorite" || action == "favorite_menu" || action == "favorites_more")
        {
            LLFavoritesBarCtrl* fav = favorites();
            if (fav)
            {
                if (action == "favorite")
                {
                    fav->fsButtonClick(in["id"].asUUID());
                }
                else if (action == "favorite_menu")
                {
                    fav->fsButtonRightClick(in["id"].asUUID(), in["x"].asInteger(), in["y"].asInteger());
                }
                else
                {
                    fav->fsMoreClicked(in["first"].asInteger());
                }
            }
        }
        else if (action == "popup_click" || action == "popup_mouse" || action == "popup_close")
        {
            Popup* p = findPopup(in["id"].asInteger());
            LLMenuGL* menu = p ? dynamic_cast<LLMenuGL*>(p->menu.get()) : nullptr;
            if (menu && menu->getVisible())
            {
                if (action == "popup_close")
                {
                    menu->setVisible(false);
                }
                else
                {
                    S32 index = in["index"].asInteger();
                    LLMenuItemGL* item = nullptr;
                    S32 i = 0;
                    for (LLMenuItemGL* candidate : *menu->getItems())
                    {
                        if (i++ == index)
                        {
                            item = candidate;
                            break;
                        }
                    }
                    if (item && action == "popup_click")
                    {
                        // LLMenuItemGL::handleMouseUp: llui would not commit a disabled or hidden item
                        if (item->getEnabled() && item->getVisible())
                        {
                            LLMenuHolderGL::setActivatedItem(item);
                            item->onCommit();
                        }
                    }
                    else if (item && in["event"].asString() == "right_down")
                    {
                        item->handleRightMouseDown(in["x"].asInteger(), in["y"].asInteger(), MASK_NONE);
                    }
                }
            }
        }
        else
        {
            LL_WARNS("UIModel") << "navbar: unknown action " << action << LL_ENDL;
        }

        adoptNewMenus(before);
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

bool rendererOwnsNavBar()
{
    return sOwns;
}

void adoptPanel(LLView* navigation_bar)
{
    if (!navigation_bar || !navigation_bar->getParent())
    {
        return;
    }
    LLView* holder = navigation_bar->getParent();
    LLView* parent = cf::mirror::makeMutedParent(holder, "navigation_bar_parent", [] { return sOwns; });
    // drawn where main_view.xml has it: behind the rest of the main view
    holder->sendChildToBack(parent);
    holder->removeChild(navigation_bar);
    parent->addChild(navigation_bar);
    sPanel = navigation_bar->getHandle();
}

void beforeDraw()
{
    for (Popup& p : sPopups)
    {
        LLView* menu = p.menu.get();
        p.hidden = menu && menu->getVisible();
        if (p.hidden)
        {
            menu->setVisible(false);
        }
    }
}

void afterDraw()
{
    for (Popup& p : sPopups)
    {
        LLView* menu = p.menu.get();
        if (p.hidden && menu)
        {
            menu->setVisible(true);
        }
        p.hidden = false;
    }
}

void reset()
{
    sOwns = false;
    sMirror.setRoot(nullptr);
    sLocationMirror.setRoot(nullptr);
    sSearchMirror.setRoot(nullptr);
    sLast = LLSD();
    sPopups.clear();
}
}
}
