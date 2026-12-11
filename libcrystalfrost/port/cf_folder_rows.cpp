/*
 * libcrystalfrost - an llui folder view published as rows (port/cf_folder_rows.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_folder_rows.h"

#include "llfocusmgr.h"
#include "llfolderview.h"
#include "llfolderviewitem.h"
#include "llfolderviewmodel.h"
#include "llfolderviewmodelinventory.h"
#include "llinventoryicon.h"
#include "llinventorymodel.h"
#include "llviewerfoldertype.h"
#include "llviewerinventory.h"
#include "lltextbox.h"
#include "lltooldraganddrop.h"
#include "lltrans.h"
#include "lluictrlfactory.h"

#include <algorithm>
#include <vector>

namespace cf
{
namespace folder_rows
{
namespace
{
    std::string imageName(const LLPointer<LLUIImage>& image)
    {
        return image.notNull() ? image->getName() : std::string();
    }

    std::string fallbackIcon(LLFolderViewModelItemInventory* inv, bool folder, bool open);

    // The rows llui shows: a folder's visible items and folders in display order (top down), an open folder's
    // contents after it.
    void collect(LLFolderViewFolder* folder, LLFolderView* root, LLSD& rows, std::string& selected)
    {
        std::vector<LLFolderViewItem*> children;
        for (LLView* child : *folder->getChildList())
        {
            LLFolderViewItem* item = dynamic_cast<LLFolderViewItem*>(child);
            if (item && item->getVisible())
            {
                children.push_back(item);
            }
        }
        std::sort(children.begin(), children.end(),
                  [](LLFolderViewItem* a, LLFolderViewItem* b) { return a->getRect().mTop > b->getRect().mTop; });
        LLFolderViewItem* drop = root->getDraggingOverItem();
        for (LLFolderViewItem* item : children)
        {
            LLFolderViewModelItem* model = item->getViewModelItem();
            if (!model)
            {
                continue;
            }
            LLFolderViewFolder* sub = dynamic_cast<LLFolderViewFolder*>(item);
            const bool open = sub && sub->isOpen();
            LLRect r;
            item->localRectToOtherView(item->getLocalRect(), &r, root);
            LLSD row = LLSD::emptyMap();
            LLFolderViewModelItemInventory* inv = dynamic_cast<LLFolderViewModelItemInventory*>(model);
            const std::string id = inv ? inv->getUUID().asString() : model->getName();
            row["id"] = id;
            row["label"] = model->getDisplayName();
            row["suffix"] = model->getLabelSuffix();
            std::string icon = imageName(open ? model->getIconOpen() : model->getIcon());
            if (icon.empty())
            {
                icon = fallbackIcon(inv, sub != nullptr, open);
            }
            row["icon"] = icon;
            row["overlay"] = imageName(model->getIconOverlay());
            row["folder"] = sub != nullptr;
            row["open"] = open;
            row["selected"] = item->isSelected();
            row["top"] = r.mTop;
            row["height"] = item->getItemHeight();
            row["indent"] = item->getIndentation();
            row["label_x"] = item->getLabelXPos();
            row["style"] = (S32)model->getLabelStyle();
            // LLFolderViewItem::draw: the favourite colour (InventoryFavoritesColorText), Firestorm's locked and
            // protected tags after the label
            static LLUICachedControl<bool> highlight_color("InventoryFavoritesColorText", true);
            row["favorite"] = item->isFavorite() && (bool)highlight_color;
            std::string tags;
            if (model->isLocked())
            {
                tags += " (" + LLTrans::getString("LockedFolder") + ") ";
            }
            if (model->isProtected())
            {
                tags += " (" + LLTrans::getString("ProtectedFolder") + ") ";
            }
            row["tags"] = tags;
            if (model->hasFilterStringMatch())
            {
                LLSD h = LLSD::emptyArray();
                h.append((S32)model->getFilterStringOffset());
                h.append((S32)model->getFilterStringSize());
                row["highlight"] = h;
            }
            if (item == drop)
            {
                row["drop"] = true;
            }
            rows.append(row);
            if (item->isSelected() && selected.empty())
            {
                selected = id;
            }
            if (open)
            {
                collect(sub, root, rows, selected);
            }
        }
    }

    // The icon's name when the folder view's image has none: what LLInvFVBridge::getIcon / LLFolderBridge::getIcon
    // name for the inventory object (LLInventoryIcon, LLViewerFolderType)
    std::string fallbackIcon(LLFolderViewModelItemInventory* inv, bool folder, bool open)
    {
        if (!inv)
        {
            return std::string();
        }
        const LLUUID id = inv->getUUID();
        if (LLViewerInventoryCategory* cat = gInventory.getCategory(id))
        {
            return LLViewerFolderType::lookupIconName(cat->getPreferredType(), open);
        }
        if (LLViewerInventoryItem* item = gInventory.getItem(id))
        {
            return LLInventoryIcon::getIconName(item->getType(), item->getInventoryType(), item->getFlags(), false);
        }
        return folder ? LLViewerFolderType::lookupIconName(LLFolderType::FT_NONE, open) : std::string();
    }

    bool isInside(LLView* view, LLView* root)
    {
        for (LLView* v = view; v; v = v->getParent())
        {
            if (v == root)
            {
                return true;
            }
        }
        return false;
    }
}

LLSD rowsOf(LLFolderView* root, LLView* status_box, std::string& selected)
{
    LLSD inv = LLSD::emptyMap();
    if (!root)
    {
        return inv;
    }
    LLSD rows = LLSD::emptyArray();
    collect(root, root, rows, selected);
    inv["rows"] = rows;
    inv["width"] = root->getRect().getWidth();
    inv["height"] = root->getRect().getHeight();
    LLSD status = LLSD::emptyMap();
    LLTextBox* text = dynamic_cast<LLTextBox*>(status_box);
    status["visible"] = text && text->getVisible();
    status["text"] = text ? text->getText() : std::string();
    inv["status"] = status;
    // folder_view_item.xml (LLFolderViewItem::Params defaults, as LLInventoryPanel creates the items)
    const LLFolderViewItem::Params& d = LLUICtrlFactory::getDefaultParams<LLFolderViewItem>();
    LLSD metrics = LLSD::emptyMap();
    metrics["arrow_size"] = (S32)d.arrow_size;
    metrics["icon_width"] = (S32)d.icon_width;
    metrics["icon_pad"] = (S32)d.icon_pad;
    metrics["text_pad"] = (S32)d.text_pad;
    metrics["item_top_pad"] = (S32)d.item_top_pad;
    inv["metrics"] = metrics;
    return inv;
}

void mouse(LLFolderView* root, const LLSD& in)
{
    if (!root || !root->isInVisibleChain())
    {
        return;
    }
    const std::string event = in["event"].asString();
    S32 x = in["x"].asInteger();
    S32 y = in["y"].asInteger();
    const MASK mask = (MASK)in["mask"].asInteger();

    LLMouseHandler* captor = gFocusMgr.getMouseCapture();
    LLToolDragAndDrop* dnd = LLToolDragAndDrop::instanceExists() ? LLToolDragAndDrop::getInstance() : nullptr;
    if (dnd && captor == dnd)
    {
        // a drag started from a row; its pointer is the drag-and-drop model's. A release the renderer sent here
        // (it had not seen the drag start) ends it without a drop.
        if (event == "up")
        {
            dnd->endDrag();
        }
        return;
    }

    // llui gives the pointer to the view that captured it (LLViewerWindow::handleAnyMouseClick, handleHover), in
    // its own coordinates: a row that took the press starts the drag from its hover
    LLView* target = root;
    LLView* captured = dynamic_cast<LLView*>(captor);
    if (captured && captured != root && isInside(captured, root))
    {
        S32 lx = x, ly = y;
        root->localPointToOtherView(x, y, &lx, &ly, captured);
        target = captured;
        x = lx;
        y = ly;
    }
    if (event == "down")                target->handleMouseDown(x, y, mask);
    else if (event == "up")             target->handleMouseUp(x, y, mask);
    else if (event == "double")         target->handleDoubleClick(x, y, mask);
    else if (event == "hover")          target->handleHover(x, y, mask);
    else if (event == "right_down")     target->handleRightMouseDown(x, y, mask);
    else if (event == "right_up")       target->handleRightMouseUp(x, y, mask);
}

LLSD Publisher::changed(LLFolderView* root, LLView* status_box)
{
    std::string selected;
    LLSD rows = rowsOf(root, status_box, selected);
    std::string notation = ll_pretty_print_sd(rows);
    if (notation == mLast)
    {
        return LLSD();
    }
    mLast = notation;
    if (selected != mSelected)
    {
        mSelected = selected;
        if (!selected.empty())
        {
            rows["scroll_to"] = selected;
        }
    }
    return rows;
}
}
}
