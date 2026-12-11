/*
 * libcrystalfrost - the texture picker's model: the channel "texture_picker" (port/cf_texturepicker_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_texturepicker_model.h"

#include "cf_dnd_model.h"
#include "cf_folder_rows.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"
#include "llfolderview.h"
#include "llfolderviewitem.h"
#include "llfolderviewmodel.h"
#include "llinventorypanel.h"
#include "lltextbox.h"
#include "lltexturectrl.h"
#include "lluictrlfactory.h"

#include <algorithm>
#include <string>
#include <vector>

namespace cf
{
namespace texture_picker
{
namespace
{
    const char* CHANNEL = "texture_picker";

    bool sOwns = false;
    cf::mirror::ViewMirror sMirror;
    LLHandle<LLFloater> sPicker;    // the mirrored picker (the one opened last)
    LLHandle<LLFloater> sBound;     // the picker the mirror and the published state are of
    bool sVisible = false;
    bool sPublished = false;
    std::string sTitle;
    std::string sPreview;           // notation of the last "preview"
    std::string sInventory;         // notation of the last "inventory" (without scroll_to)
    std::string sSelected;          // the selected row last published

    void forget()
    {
        sMirror.setRoot(nullptr);
        sBound = LLHandle<LLFloater>();
        sPublished = false;
        sTitle.clear();
        sPreview.clear();
        sInventory.clear();
        sSelected.clear();
    }

    LLFloaterTexturePicker* bind()
    {
        LLFloater* floater = sPicker.get();
        if (sBound.get() != floater)
        {
            forget();
            if (floater)
            {
                sBound = floater->getHandle();
                // the inventory panel's folder view is published as "inventory" rows
                sMirror.setSkip([](LLView* view) { return dynamic_cast<LLInventoryPanel*>(view) != nullptr; });
                sMirror.setRoot(floater);
            }
        }
        return dynamic_cast<LLFloaterTexturePicker*>(floater);
    }

    void publishKind(const char* kind)
    {
        LLSD m = LLSD::emptyMap();
        m["kind"] = kind;
        cf::uimodel::publish(CHANNEL, m);
    }

    LLSD inventoryOf(LLFloaterTexturePicker* picker, std::string& selected)
    {
        LLInventoryPanel* panel = picker->rendererInventory();
        LLFolderView* root = panel ? panel->getRootFolder() : nullptr;
        if (!root)
        {
            return LLSD::emptyMap();
        }
        return cf::folder_rows::rowsOf(root, root->findChild<LLTextBox>(panel->getName(), false), selected);
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        LLHandle<LLFloater> before = sBound;
        LLFloaterTexturePicker* picker = bind();
        const bool visible = picker && picker->getVisible() && !picker->isMinimized();
        if (!visible)
        {
            if (sVisible)
            {
                sVisible = false;
                publishKind("close");
            }
            return;
        }
        if (!sVisible || before.get() != sBound.get())
        {
            sVisible = true;
            publishKind("open");
        }
        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = picker->getCurrentTitle();
        if (!sPublished || title != sTitle)
        {
            sTitle = title;
            message["title"] = title;
            any = true;
        }
        LLSD widgets = sMirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        LLSD preview = picker->rendererPreview();
        std::string notation = ll_pretty_print_sd(preview);
        if (notation != sPreview)
        {
            sPreview = notation;
            message["preview"] = preview;
            any = true;
        }
        std::string selected;
        LLSD inventory = inventoryOf(picker, selected);
        notation = ll_pretty_print_sd(inventory);
        if (notation != sInventory)
        {
            sInventory = notation;
            if (selected != sSelected)
            {
                sSelected = selected;
                if (!selected.empty())
                {
                    inventory["scroll_to"] = selected;
                }
            }
            message["inventory"] = inventory;
            any = true;
        }
        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(CHANNEL, message);
        }
        sPublished = true;
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            sVisible = false;
            forget();
            return;
        }
        if (!sOwns)
        {
            return;
        }
        LLFloaterTexturePicker* picker = bind();
        if (!picker)
        {
            return;
        }
        if (action == "close")
        {
            picker->closeFloater();
        }
        else if (action == "inv_mouse")
        {
            LLInventoryPanel* panel = picker->rendererInventory();
            LLFolderView* root = panel ? panel->getRootFolder() : nullptr;
            if (!root || !panel->getVisible())
            {
                return;
            }
            cf::folder_rows::mouse(root, in);
        }
        else if (!sMirror.handleAction(in))
        {
            LL_WARNS("UIModel") << CHANNEL << ": unknown action " << action << LL_ENDL;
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
    // port/cf_dnd_model.h: {channel: "texture_picker", name}: a view of the picker by its published name
    // (LLFloaterTexturePicker::handleDragAndDrop takes a texture or material dropped on it)
    cf::dnd::registerResolver(CHANNEL, [](const LLSD& target) -> LLView*
    {
        LLFloaterTexturePicker* picker = sOwns ? bind() : nullptr;
        return picker && picker->getVisible() ? sMirror.find(target["name"].asString()) : nullptr;
    });
}

bool rendererOwns()
{
    return sOwns;
}

void shown(LLFloater* picker)
{
    if (picker)
    {
        sPicker = picker->getHandle();
    }
}

void gone(LLFloater* picker)
{
    if (picker && sPicker.get() == picker)
    {
        sPicker = LLHandle<LLFloater>();
    }
}
}
}
