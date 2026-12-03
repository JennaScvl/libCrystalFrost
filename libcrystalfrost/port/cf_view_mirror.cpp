/*
 * libcrystalfrost - a real llui panel published to the renderer by its widgets' XUI names (port/cf_view_mirror.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_view_mirror.h"

#include "lllayoutstack.h"

#include "../client/cf_ui_draw.h"

#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcolorswatch.h"
#include "llcombobox.h"
#include "lliconctrl.h"
#include "lllineeditor.h"
#include "llradiogroup.h"
#include "llscrolllistctrl.h"
#include "llscrolllistcell.h"
#include "llscrolllistitem.h"
#include "llsdserialize.h"
#include "llsearchablecontrol.h"
#include "llsearcheditor.h"
#include "llslider.h"
#include "llsliderctrl.h"
#include "llspinctrl.h"
#include "lltabcontainer.h"
#include "lltextbase.h"
#include "lltextbox.h"
#include "lltexteditor.h"
#include "lltexturectrl.h"
#include "lluictrl.h"
#include "lluiimage.h"

#include <optional>
#include <sstream>

namespace cf
{
namespace mirror
{
namespace
{
    struct TextAccess : public LLTextBase
    {
        static LLUIColor LLTextBase::* fgColor() { return &TextAccess::mFgColor; }
        static LLUIColor LLTextBase::* readOnlyFgColor() { return &TextAccess::mReadOnlyFgColor; }
    };

    struct ButtonAccess : public LLButton
    {
        static LLPointer<LLUIImage> LLButton::* imageUnselected() { return &ButtonAccess::mImageUnselected; }
        static LLPointer<LLUIImage> LLButton::* imageSelected() { return &ButtonAccess::mImageSelected; }
        static LLPointer<LLUIImage> LLButton::* imageDisabled() { return &ButtonAccess::mImageDisabled; }
        static LLPointer<LLUIImage> LLButton::* imageDisabledSelected() { return &ButtonAccess::mImageDisabledSelected; }
    };

    struct SwatchAccess : public LLColorSwatchCtrl
    {
        static bool LLColorSwatchCtrl::* valid() { return &SwatchAccess::mValid; }
    };

    struct SearchAccess : public LLSearchEditor
    {
        static void (LLSearchEditor::*keystroke())() { return &SearchAccess::handleKeystroke; }
    };

    bool isEditor(LLView* view)
    {
        if (dynamic_cast<LLLineEditor*>(view) || dynamic_cast<LLSearchEditor*>(view))
        {
            return true;
        }
        LLTextEditor* text = dynamic_cast<LLTextEditor*>(view);
        return text && !text->getReadOnly();
    }


    LLSD rowOf(LLScrollListCtrl* list, LLScrollListItem* item, S32 index)
    {
        LLSD row = LLSD::emptyMap();
        row["id"] = std::to_string(index);
        LLSD cols = LLSD::emptyMap();
        bool icon_done = false;
        bool check_done = false;
        for (S32 c = 0; c < item->getNumColumns(); ++c)
        {
            LLScrollListCell* cell = item->getColumn(c);
            LLScrollListColumn* column = list->getColumn(c);
            if (!cell)
            {
                continue;
            }
            const std::string name = column ? column->mName : std::to_string(c);
            if (LLScrollListCheck* check = dynamic_cast<LLScrollListCheck*>(cell))
            {
                if (!check_done)
                {
                    check_done = true;
                    LLSD box = LLSD::emptyMap();
                    box["value"] = check->getValue().asBoolean();
                    LLCheckBoxCtrl* ctrl = check->getCheckBox();
                    box["enabled"] = ctrl ? ctrl->getEnabled() : true;
                    row["check"] = box;
                }
                cols[name] = std::string();
            }
            else if (dynamic_cast<LLScrollListIcon*>(cell))
            {
                if (!icon_done)
                {
                    icon_done = true;
                    row["icon"] = cell->getValue().asString();
                }
                cols[name] = std::string();
            }
            else
            {
                cols[name] = cell->getValue().asString();
            }
        }
        row["cols"] = cols;
        if (!item->getEnabled())
        {
            row["enabled"] = false;
        }
        return row;
    }

    LLTextBox* commentOf(LLScrollListCtrl* list)
    {
        for (LLView* child : *list->getChildList())
        {
            if (LLTextBox* text = dynamic_cast<LLTextBox*>(child))
            {
                return text;
            }
        }
        return nullptr;
    }

    bool pointOnRow(LLScrollListCtrl* list, S32 index, S32 column, S32& x, S32& y)
    {
        list->updateSort();
        std::vector<LLScrollListItem*> items = list->getAllData();
        if (index < 0 || index >= (S32)items.size())
        {
            return false;
        }
        LLScrollListItem* item = items[index];
        list->setScrollPos(index);
        const S32 width = list->getRect().getWidth();
        const S32 height = list->getRect().getHeight();
        x = -1;
        for (S32 px = 1; px < width - 1; ++px)
        {
            if (list->getColumnIndexFromOffset(px) == column)
            {
                S32 end = px;
                while (end + 1 < width - 1 && list->getColumnIndexFromOffset(end + 1) == column)
                {
                    ++end;
                }
                x = (px + end) / 2;
                break;
            }
        }
        if (x < 0)
        {
            return false;
        }
        for (S32 py = height - 1; py >= 0; --py)
        {
            if (list->hitItem(x, py) == item)
            {
                S32 low = py;
                while (low - 1 >= 0 && list->hitItem(x, low - 1) == item)
                {
                    --low;
                }
                y = (py + low) / 2;
                return true;
            }
        }
        return false;
    }

    S32 selectColumnOf(LLScrollListCtrl* list, S32 index)
    {
        std::vector<LLScrollListItem*> items = list->getAllData();
        if (index < 0 || index >= (S32)items.size())
        {
            return 0;
        }
        LLScrollListItem* item = items[index];
        for (S32 c = 0; c < item->getNumColumns(); ++c)
        {
            LLScrollListCell* cell = item->getColumn(c);
            LLScrollListColumn* column = list->getColumn(c);
            if (cell && !dynamic_cast<LLScrollListCheck*>(cell) && column && column->getWidth() > 2)
            {
                return c;
            }
        }
        return 0;
    }

    S32 checkColumnOf(LLScrollListCtrl* list, S32 index)
    {
        std::vector<LLScrollListItem*> items = list->getAllData();
        if (index < 0 || index >= (S32)items.size())
        {
            return -1;
        }
        LLScrollListItem* item = items[index];
        for (S32 c = 0; c < item->getNumColumns(); ++c)
        {
            if (dynamic_cast<LLScrollListCheck*>(item->getColumn(c)))
            {
                return c;
            }
        }
        return -1;
    }

    void clickRow(LLScrollListCtrl* list, S32 index, S32 column, MASK mask, bool double_click)
    {
        S32 x = 0;
        S32 y = 0;
        if (!pointOnRow(list, index, column, x, y))
        {
            LL_WARNS("UIModel") << "view mirror: row " << index << " of '" << list->getName() << "' can't be clicked" << LL_ENDL;
            return;
        }
        list->handleMouseDown(x, y, mask);
        list->handleMouseUp(x, y, mask);
        if (double_click)
        {
            list->handleDoubleClick(x, y, mask);
        }
    }

    S32 rowIndex(const LLSD& id)
    {
        const std::string text = id.asString();
        if (text.empty() || !std::isdigit((unsigned char)text[0]))
        {
            return -1;
        }
        return std::atoi(text.c_str());
    }

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    std::string hex(const LLColor4& c)
    {
        LLColor4U u(c);
        return llformat("#%02X%02X%02X%02X", u.mV[0], u.mV[1], u.mV[2], u.mV[3]);
    }

    std::string imageName(const LLPointer<LLUIImage>& image)
    {
        return image.notNull() ? image->getName() : std::string();
    }

    bool isCompound(LLView* view)
    {
        return dynamic_cast<LLButton*>(view) || dynamic_cast<LLCheckBoxCtrl*>(view) || dynamic_cast<LLComboBox*>(view)
            || dynamic_cast<LLLineEditor*>(view) || dynamic_cast<LLSearchEditor*>(view) || dynamic_cast<LLTextBase*>(view)
            || dynamic_cast<LLScrollListCtrl*>(view)
            || dynamic_cast<LLSliderCtrl*>(view) || dynamic_cast<LLSlider*>(view)
            || dynamic_cast<LLSpinCtrl*>(view) || dynamic_cast<LLRadioGroup*>(view)
            || dynamic_cast<LLColorSwatchCtrl*>(view) || dynamic_cast<LLTextureCtrl*>(view);
    }

    bool tabButtonEnabled(LLTabContainer* tabs, LLPanel* panel)
    {
        LLButton* button = tabs->findChild<LLButton>("htab_" + panel->getName(), false);
        if (!button)
        {
            button = tabs->findChild<LLButton>("vtab_" + panel->getName(), false);
        }
        return !button || button->getEnabled();
    }

    LLSD stateOf(LLView* view, LLLineEditor*& editor_out, std::string& editor_text, bool display_text)
    {
        editor_out = nullptr;
        LLSD w = LLSD::emptyMap();
        w["visible"] = view->getVisible();
        w["enabled"] = view->getEnabled();
        w["tooltip"] = view->getToolTip();
        if (LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(view); ctrl && ctrl->getTentative())
        {
            w["tentative"] = true;
        }
        if (const ll::ui::SearchableControl* searchable = dynamic_cast<const ll::ui::SearchableControl*>(view);
            searchable && searchable->getHighlighted())
        {
            w["highlighted"] = true;
        }
        if (LLButton* button = dynamic_cast<LLButton*>(view))
        {
            bool toggled = button->getToggleState();
            w["label"] = button->getCurrentLabel().getString();
            w["toggled"] = toggled;
            LLPointer<LLUIImage> image = toggled ? button->*ButtonAccess::imageSelected() : button->*ButtonAccess::imageUnselected();
            if (!button->getEnabled())
            {
                LLPointer<LLUIImage> disabled = toggled ? button->*ButtonAccess::imageDisabledSelected()
                                                        : button->*ButtonAccess::imageDisabled();
                if (disabled.notNull())
                {
                    image = disabled;
                }
            }
            w["image"] = imageName(image);
        }
        else if (LLSearchEditor* search = dynamic_cast<LLSearchEditor*>(view))
        {
            editor_text = search->getValue().asString();
            w["text"] = editor_text;
        }
        else if (LLLineEditor* line = dynamic_cast<LLLineEditor*>(view))
        {
            editor_out = line;
            editor_text = line->getText();
            w["text"] = editor_text;
        }
        else if (LLTextBase* text = dynamic_cast<LLTextBase*>(view))
        {
            w["text"] = display_text ? wstring_to_utf8str(text->getViewModel()->getDisplay()) : text->getText();
            const LLUIColor& color = text->getReadOnly() ? text->*TextAccess::readOnlyFgColor() : text->*TextAccess::fgColor();
            w["color"] = hex(color.get());
        }
        else if (LLIconCtrl* icon = dynamic_cast<LLIconCtrl*>(view))
        {
            w["image"] = imageName(icon->getImage());
        }
        else if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(view))
        {
            w["value"] = check->getValue().asBoolean();
        }
        else if (LLComboBox* combo = dynamic_cast<LLComboBox*>(view))
        {
            LLSD items = LLSD::emptyArray();
            for (LLScrollListItem* item : combo->getAllData())
            {
                LLSD entry = LLSD::emptyMap();
                LLScrollListCell* cell = item ? item->getColumn(0) : nullptr;
                entry["label"] = cell ? cell->getValue().asString() : std::string();
                entry["value"] = item ? item->getValue().asString() : std::string();
                items.append(entry);
            }
            w["items"] = items;
            w["index"] = combo->getCurrentIndex();
        }
        else if (LLSpinCtrl* spin = dynamic_cast<LLSpinCtrl*>(view))
        {
            w["value"] = (LLSD::Real)spin->getValueF32();
            w["min"] = (LLSD::Real)spin->getMinValue();
            w["max"] = (LLSD::Real)spin->getMaxValue();
            w["increment"] = (LLSD::Real)spin->getIncrement();
            if (LLLineEditor* spin_editor = spin->findChild<LLLineEditor>("SpinCtrl Editor", false))
            {
                w["text"] = spin_editor->getText();
            }
        }
        else if (LLRadioGroup* radio = dynamic_cast<LLRadioGroup*>(view))
        {
            w["index"] = radio->getSelectedIndex();
        }
        else if (LLColorSwatchCtrl* swatch = dynamic_cast<LLColorSwatchCtrl*>(view))
        {
            const LLColor4& c = swatch->get();
            LLSD color = LLSD::emptyArray();
            for (S32 i = 0; i < 4; ++i)
            {
                color.append((LLSD::Real)c.mV[i]);
            }
            w["color"] = color;
            w["valid"] = swatch->*SwatchAccess::valid();
        }
        else if (LLTextureCtrl* texture = dynamic_cast<LLTextureCtrl*>(view))
        {
            const LLUUID& id = texture->getImageAssetID();
            w["image_id"] = id.notNull() ? id.asString() : std::string("default");
        }
        else if (LLTabContainer* tabs = dynamic_cast<LLTabContainer*>(view))
        {
            LLSD enabled = LLSD::emptyMap();
            for (S32 i = 0; i < tabs->getTabCount(); ++i)
            {
                if (LLPanel* panel = tabs->getPanelByIndex(i))
                {
                    enabled[panel->getName()] = tabButtonEnabled(tabs, panel);
                }
            }
            w["tabs_enabled"] = enabled;
            LLSD shown = LLSD::emptyMap();
            for (S32 i = 0; i < tabs->getTabCount(); ++i)
            {
                if (LLPanel* panel = tabs->getPanelByIndex(i))
                {
                    shown[panel->getName()] = tabs->getTabVisibility(panel);
                }
            }
            w["tabs_visible"] = shown;
        }
        else if (LLSliderCtrl* slider_ctrl = dynamic_cast<LLSliderCtrl*>(view))
        {
            w["value"] = (LLSD::Real)slider_ctrl->getValueF32();
            if (LLLineEditor* slider_editor = slider_ctrl->findChild<LLLineEditor>("slider editor", false))
            {
                w["text"] = slider_editor->getText();
            }
            else if (LLTextBox* slider_text = slider_ctrl->findChild<LLTextBox>("slider text", false))
            {
                w["text"] = slider_text->getText();
            }
        }
        else if (LLSlider* slider = dynamic_cast<LLSlider*>(view))
        {
            w["value"] = (LLSD::Real)slider->getValueF32();
        }
        if (LLLayoutPanel* layout_panel = dynamic_cast<LLLayoutPanel*>(view))
        {
            w["collapsed"] = layout_panel->isCollapsed();
            w["target_dim"] = layout_panel->getTargetDim();
        }
        return w;
    }

    void walkUnique(LLView* view, LLView* root, std::map<std::string, LLView*>& named, std::map<std::string, int>& seen,
                    const std::function<bool(LLView*)>& skip, bool skipping = false)
    {
        if (view != root && !skipping && skip && skip(view))
        {
            skipping = true;
        }
        if (view != root && !view->getName().empty())
        {
            int n = ++seen[view->getName()];
            const std::string key = n == 1 ? view->getName() : view->getName() + "#" + std::to_string(n);
            if (!skipping && !named.count(key))
            {
                named[key] = view;
            }
        }
        if (view != root && isCompound(view))
        {
            return;
        }
        const LLView::child_list_t* children = view->getChildList();
        for (auto it = children->rbegin(); it != children->rend(); ++it)
        {
            walkUnique(*it, root, named, seen, skip, skipping);
        }
    }

    void walk(LLView* view, LLView* root, std::map<std::string, LLView*>& named,
              const std::function<bool(LLView*)>& skip)
    {
        if (view != root && skip && skip(view))
        {
            return;
        }
        if (view != root && !view->getName().empty() && !named.count(view->getName()))
        {
            named[view->getName()] = view;
        }
        if (view != root && isCompound(view))
        {
            return;
        }
        for (LLView* child : *view->getChildList())
        {
            walk(child, root, named, skip);
        }
    }

    class MutedParent : public LLView
    {
    public:
        MutedParent(const LLView::Params& p, std::function<bool()> owned) : LLView(p), mOwned(std::move(owned)) {}

        void draw() override
        {
            std::optional<cf::ui::drawlist::Mute> mute;
            if (mOwned())
            {
                mute.emplace();
            }
            LLView::draw();
        }

        bool handleHover(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleHover(x, y, mask);
        }
        bool handleMouseDown(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleMouseDown(x, y, mask);
        }
        bool handleMouseUp(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleMouseUp(x, y, mask);
        }
        bool handleRightMouseDown(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleRightMouseDown(x, y, mask);
        }
        bool handleRightMouseUp(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleRightMouseUp(x, y, mask);
        }
        bool handleMiddleMouseDown(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleMiddleMouseDown(x, y, mask);
        }
        bool handleMiddleMouseUp(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleMiddleMouseUp(x, y, mask);
        }
        bool handleDoubleClick(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleDoubleClick(x, y, mask);
        }
        bool handleScrollWheel(S32 x, S32 y, S32 clicks) override
        {
            return !mOwned() && LLView::handleScrollWheel(x, y, clicks);
        }
        bool handleToolTip(S32 x, S32 y, MASK mask) override
        {
            return !mOwned() && LLView::handleToolTip(x, y, mask);
        }

        bool owned() const { return mOwned(); }

    private:
        std::function<bool()> mOwned;
    };
}

void ViewMirror::setRoot(LLView* root)
{
    mRoot = root ? root->getHandle() : LLHandle<LLView>();
    invalidate();
}

LLView* ViewMirror::root() const
{
    return mRoot.get();
}

void ViewMirror::invalidate()
{
    mPublished.clear();
    mListHeaders.clear();
    mListRows.clear();
}

LLView* ViewMirror::find(const std::string& name) const
{
    LLView* root = mRoot.get();
    if (!root || name.empty())
    {
        return nullptr;
    }
    std::map<std::string, LLView*> named = this->named();
    auto it = named.find(name);
    return it != named.end() ? it->second : nullptr;
}

void ViewMirror::setSkip(std::function<bool(LLView*)> skip)
{
    mSkip = std::move(skip);
    invalidate();
}

void ViewMirror::setUniqueNames(bool unique)
{
    mUniqueNames = unique;
    invalidate();
}

std::map<std::string, LLView*> ViewMirror::named() const
{
    std::map<std::string, LLView*> named;
    LLView* root = mRoot.get();
    if (root)
    {
        if (mUniqueNames)
        {
            std::map<std::string, int> seen;
            walkUnique(root, root, named, seen, mSkip);
        }
        else
        {
            walk(root, root, named, mSkip);
        }
    }
    return named;
}

LLSD ViewMirror::changedWidgets()
{
    LLSD changed = LLSD::emptyMap();
    LLView* root = mRoot.get();
    if (!root)
    {
        return changed;
    }
    std::map<std::string, LLView*> named = this->named();
    for (const auto& [name, view] : named)
    {
        LLLineEditor* editor = nullptr;
        std::string editor_text;
        LLSD w = stateOf(view, editor, editor_text, mDisplayText);
        if (w.has("text") && (isEditor(view) || dynamic_cast<LLSliderCtrl*>(view)))
        {
            if (dynamic_cast<LLSliderCtrl*>(view))
            {
                editor_text = w["text"].asString();
            }
            auto known = mEditorText.find(name);
            if (known == mEditorText.end() || known->second != editor_text)
            {
                mEditorText[name] = editor_text;
                ++mEditorRev[name];
            }
            w["rev"] = mEditorRev[name];
        }
        std::string text = notation(w);
        auto was = mPublished.find(name);
        if (was != mPublished.end() && was->second == text)
        {
            continue;
        }
        mPublished[name] = text;
        changed[name] = w;
    }
    return changed;
}

LLSD ViewMirror::changedLists()
{
    LLSD changed = LLSD::emptyMap();
    if (!mRoot.get())
    {
        return changed;
    }
    for (const auto& [name, view] : named())
    {
        LLScrollListCtrl* list = dynamic_cast<LLScrollListCtrl*>(view);
        if (!list)
        {
            continue;
        }
        list->updateSort();
        std::vector<LLScrollListItem*> items = list->getAllData();
        LLSD header = LLSD::emptyMap();
        header["visible"] = list->getVisible();
        header["enabled"] = list->getEnabled();
        LLTextBox* comment = commentOf(list);
        header["comment"] = items.empty() && comment ? comment->getText() : std::string();
        header["sort"] = list->getSortColumnName();
        header["ascending"] = list->getSortAscending();
        LLSD rows = LLSD::emptyArray();
        LLSD selected = LLSD::emptyArray();
        for (S32 i = 0; i < (S32)items.size(); ++i)
        {
            if (!items[i])
            {
                continue;
            }
            rows.append(rowOf(list, items[i], i));
            if (items[i]->getSelected())
            {
                selected.append(std::to_string(i));
            }
        }
        LLSD entry = LLSD::emptyMap();
        const std::string header_text = notation(header);
        if (mListHeaders[name] != header_text)
        {
            mListHeaders[name] = header_text;
            entry["header"] = header;
        }
        LLSD content = LLSD::emptyMap();
        content["rows"] = rows;
        content["selected"] = selected;
        const std::string rows_text = notation(content);
        if (mListRows[name] != rows_text)
        {
            mListRows[name] = rows_text;
            entry["rows"] = rows;
            entry["selected"] = selected;
        }
        if (entry.size() > 0)
        {
            changed[name] = entry;
        }
    }
    return changed;
}

bool ViewMirror::handleAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    if (action == "select" || action == "double_click" || action == "check" || action == "sort")
    {
        const std::string name = in["list"].asString();
        LLScrollListCtrl* list = dynamic_cast<LLScrollListCtrl*>(find(name));
        if (!list)
        {
            LL_WARNS("UIModel") << "view mirror: no list '" << name << "' for " << action << LL_ENDL;
            return true;
        }
        mListRows.erase(name);
        mListHeaders.erase(name);
        if (!list->getVisible() || !list->getEnabled())
        {
            return true;
        }
        if (action == "select")
        {
            LLScrollListColumn* clicked = in.has("column") ? list->getColumn(in["column"].asString()) : nullptr;
            bool first = true;
            for (const LLSD& id : llsd::inArray(in["ids"]))
            {
                const S32 index = rowIndex(id);
                const S32 column = first && clicked ? clicked->mIndex : selectColumnOf(list, index);
                clickRow(list, index, column, first ? MASK_NONE : MASK_CONTROL, false);
                first = false;
            }
            if (first)
            {
                list->deselectAllItems();
            }
        }
        else if (action == "double_click")
        {
            const S32 index = rowIndex(in["row"]);
            clickRow(list, index, selectColumnOf(list, index), MASK_NONE, true);
        }
        else if (action == "check")
        {
            const S32 index = rowIndex(in["row"]);
            const S32 column = checkColumnOf(list, index);
            std::vector<LLScrollListItem*> items = list->getAllData();
            if (column >= 0 && index < (S32)items.size()
                && items[index]->getColumn(column)->getValue().asBoolean() != in["value"].asBoolean())
            {
                clickRow(list, index, column, MASK_NONE, false);
            }
        }
        else
        {
            if (LLScrollListColumn* column = list->getColumn(in["column"].asString()))
            {
                const bool ascending = in.has("ascending") ? in["ascending"].asBoolean() : true;
                for (int tries = 0; tries < 2; ++tries)
                {
                    LLScrollListCtrl::onClickColumn(column);
                    if (list->getSortAscending() == ascending)
                    {
                        break;
                    }
                }
            }
        }
        return true;
    }
    if (action != "button" && action != "mouse" && action != "commit" && action != "edit")
    {
        return false;
    }
    LLView* view = find(in["name"].asString());
    if (!view)
    {
        LL_WARNS("UIModel") << "view mirror: no view '" << in["name"].asString() << "' for " << action << LL_ENDL;
        return true;
    }
    S32 x = view->getRect().getWidth() / 2;
    S32 y = view->getRect().getHeight() / 2;
    if (dynamic_cast<LLCheckBoxCtrl*>(view))
    {
        if (LLView* box = view->findChildView("CheckboxCtrl Button", false))
        {
            x = box->getRect().getCenterX();
            y = box->getRect().getCenterY();
        }
    }
    if (action == "button")
    {
        if (view->getVisible() && view->getEnabled())
        {
            view->handleMouseDown(x, y, MASK_NONE);
            view->handleMouseUp(x, y, MASK_NONE);
        }
        else
        {
            LL_WARNS("UIModel") << "view mirror: button '" << in["name"].asString() << "' is "
                                << (view->getVisible() ? "" : "hidden ") << (view->getEnabled() ? "" : "disabled")
                                << ": not clicked" << LL_ENDL;
        }
    }
    else if (action == "mouse")
    {
        const std::string event = in["event"].asString();
        if (event == "down")            view->handleMouseDown(x, y, MASK_NONE);
        else if (event == "up")         view->handleMouseUp(x, y, MASK_NONE);
        else if (event == "right_down") view->handleRightMouseDown(x, y, MASK_NONE);
        else if (event == "right_up")   view->handleRightMouseUp(x, y, MASK_NONE);
        else if (event == "double")     view->handleDoubleClick(x, y, MASK_NONE);
        else if (event == "enter")      view->onMouseEnter(x, y, MASK_NONE);
        else if (event == "leave")      view->onMouseLeave(x, y, MASK_NONE);
    }
    else if (action == "commit")
    {
        LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(view);
        if (!ctrl)
        {
            return true;
        }
        if (LLComboBox* combo = dynamic_cast<LLComboBox*>(ctrl); combo && in.has("index"))
        {
            combo->setCurrentByIndex(in["index"].asInteger());
        }
        else if (LLRadioGroup* radio = dynamic_cast<LLRadioGroup*>(ctrl); radio && in.has("index"))
        {
            radio->setSelectedIndex(in["index"].asInteger());
        }
        else if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(ctrl))
        {
            const bool value = in["value"].asBoolean();
            LLButton* box = check->findChild<LLButton>("CheckboxCtrl Button", false);
            if (box)
            {
                box->setToggleState(value);
            }
            else
            {
                check->setValue(value);
            }
        }
        else if (in.has("text"))
        {
            ctrl->setValue(in["text"]);
            mEditorText[ctrl->getName()] = in["text"].asString();
        }
        else
        {
            ctrl->setValue(in["value"]);
        }
        ctrl->onCommit();
    }
    else // "edit"
    {
        const std::string text = in["text"].asString();
        mEditorText[view->getName()] = text;
        if (LLSearchEditor* search = dynamic_cast<LLSearchEditor*>(view))
        {
            search->setText(text);
            (search->*SearchAccess::keystroke())();
        }
        else if (LLLineEditor* line = dynamic_cast<LLLineEditor*>(view))
        {
            line->setText(text);
            line->onKeystroke();
        }
        else if (LLTextEditor* editor = dynamic_cast<LLTextEditor*>(view); editor && !editor->getReadOnly())
        {
            editor->setText(text);
        }
    }
    return true;
}

bool rendererOwns(const LLView* view)
{
    for (const LLView* v = view; v; v = v->getParent())
    {
        if (const MutedParent* muted = dynamic_cast<const MutedParent*>(v))
        {
            return muted->owned();
        }
    }
    return false;
}

LLView* makeMutedParent(LLView* holder, const std::string& name, std::function<bool()> owned)
{
    LLView::Params p;
    p.name(name);
    p.rect(holder->getLocalRect());
    p.follows.flags(FOLLOWS_ALL);
    p.mouse_opaque(false);
    MutedParent* parent = new MutedParent(p, std::move(owned));
    holder->addChild(parent);
    return parent;
}
}
}
