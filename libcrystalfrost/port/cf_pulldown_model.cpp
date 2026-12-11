/*
 * libcrystalfrost - the status bar's pulldowns' model: the channel "pulldown" (port/cf_pulldown_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_pulldown_model.h"

#include "cf_prefs_unwired.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llcheckboxctrl.h"
#include "llcontrol.h"
#include "llpanelpulldown.h"
#include "llscrolllistcell.h"
#include "llscrolllistcolumn.h"
#include "llscrolllistctrl.h"
#include "llscrolllistitem.h"
#include "llsdserialize.h"
#include "llstatusbar.h"
#include "lluictrl.h"

#include <map>
#include <sstream>
#include <string>

namespace cf
{
namespace pulldown
{
const std::string CHANNEL = "pulldown";

namespace
{
    struct Panel
    {
        const char*                         key;        // the protocol's panel key
        const char*                         root;       // the XUI root's name (LLStatusBar's child)
        std::map<std::string, std::string>  unported;   // widget -> what it needs that is not ported

        cf::mirror::ViewMirror              mirror;
        LLHandle<LLView>                    view;
        bool                                published = false;  // the first "state" went out
        bool                                visible = false;
        F32                                 alpha = -1.f;
        S32                                 width = -1;
        S32                                 height = -1;
        std::map<std::string, std::string>  lists;      // list -> its rows and selection as last published
        std::map<std::string, std::string>  headers;    // list -> its header as last published
    };

    // The widgets whose callbacks' targets are not ported (CF-PORT-NEXT in their panels' ports).
    const char* MEDIA = "media (LLViewerMedia, parcel media)";
    Panel sPanels[] = {
        { "volume", "volumepulldown_floater", {} },
        { "presets_camera", "presets_camera_pulldown", { { "open_prefs_btn", "the camera controls window" } } },
        { "presets", "presets_pulldown", { { "open_autofps_btn", "the performance window" } } },
        { "nearby_media", "nearby_media", {
              { "all_nearby_media_disable_btn", MEDIA }, { "all_nearby_media_enable_btn", MEDIA },
              { "show_combo", MEDIA }, { "media_list", MEDIA }, { "stop_btn", MEDIA }, { "play_btn", MEDIA },
              { "pause_btn", MEDIA }, { "volume_slider", MEDIA }, { "mute_btn", MEDIA }, { "zoom_btn", MEDIA },
              { "unzoom_btn", MEDIA } } },
    };

    bool sOwns = false;
    LLHandle<LLView> sStatusBar;

    std::string notation(const LLSD& sd)
    {
        std::ostringstream out;
        LLSDSerialize::toNotation(sd, out);
        return out.str();
    }

    Panel* panelOf(const std::string& key)
    {
        for (Panel& p : sPanels)
        {
            if (key == p.key)
            {
                return &p;
            }
        }
        return nullptr;
    }

    void forget(Panel& p)
    {
        p.mirror.setRoot(nullptr);
        p.view = LLHandle<LLView>();
        p.published = false;
        p.visible = false;
        p.alpha = -1.f;
        p.width = p.height = -1;
        p.lists.clear();
        p.headers.clear();
    }

    // The panels are LLStatusBar's children (its postBuild): bound again whenever the status bar is a new one.
    void bind()
    {
        LLView* status_bar = gStatusBar;
        if (sStatusBar.get() == status_bar && (!status_bar || sPanels[0].view.get()))
        {
            return;
        }
        sStatusBar = status_bar ? status_bar->getHandle() : LLHandle<LLView>();
        for (Panel& p : sPanels)
        {
            forget(p);
            LLPanelPulldown* panel = status_bar ? status_bar->findChild<LLPanelPulldown>(p.root, false) : nullptr;
            if (panel)
            {
                p.view = panel->getHandle();
                p.mirror.setUniqueNames(true);
                p.mirror.setRoot(panel);
            }
        }
    }

    // A row's id: its UUID, else its index.
    std::string rowId(LLScrollListItem* item, size_t index)
    {
        const LLUUID id = item->getUUID();
        return id.notNull() ? id.asString() : std::to_string(index);
    }

    LLSD rowsOf(LLScrollListCtrl* list, LLSD& selected)
    {
        LLSD rows = LLSD::emptyArray();
        selected = LLSD::emptyArray();
        std::vector<LLScrollListItem*> items = list->getAllData();
        for (size_t i = 0; i < items.size(); ++i)
        {
            LLScrollListItem* item = items[i];
            LLSD row = LLSD::emptyMap();
            row["id"] = rowId(item, i);
            LLSD cols = LLSD::emptyMap();
            for (S32 c = 0; c < item->getNumColumns(); ++c)
            {
                LLScrollListCell* cell = item->getColumn(c);
                LLScrollListColumn* column = list->getColumn(c);
                if (!cell || !column)
                {
                    continue;
                }
                if (LLScrollListCheck* check = dynamic_cast<LLScrollListCheck*>(cell))
                {
                    LLSD box = LLSD::emptyMap();
                    box["value"] = check->getCheckBox() ? check->getCheckBox()->getValue().asBoolean() : false;
                    box["enabled"] = check->getCheckBox() ? check->getCheckBox()->getEnabled() : false;
                    row["check"] = box;
                    continue;
                }
                const std::string value = cell->getValue().asString();
                cols[column->mName] = value;
                if (dynamic_cast<LLScrollListIcon*>(cell) && !value.empty())
                {
                    row["icon"] = value;
                }
            }
            row["cols"] = cols;
            if (!item->getEnabled())
            {
                row["enabled"] = false;
            }
            if (item->getSelected())
            {
                selected.append(row["id"]);
            }
            rows.append(row);
        }
        return rows;
    }

    void flushPanel(Panel& p)
    {
        LLView* view = p.view.get();
        if (!view)
        {
            return;
        }
        LLPanelPulldown* panel = dynamic_cast<LLPanelPulldown*>(view);
        const bool visible = view->getVisible();
        // a hidden panel publishes only that it hid (its widgets go out when it shows again)
        if (p.published && !visible && !p.visible)
        {
            return;
        }

        LLSD message = LLSD::emptyMap();
        bool any = false;
        if (!p.published || visible != p.visible)
        {
            message["visible"] = visible;
            p.visible = visible;
            any = true;
        }
        // LLPanelPulldown::draw's fade, in hundredths
        const F32 alpha = panel ? ll_round(panel->getFadeAlpha() * 100.f) / 100.f : 1.f;
        if (alpha != p.alpha)
        {
            message["alpha"] = alpha;
            p.alpha = alpha;
            any = true;
        }
        const S32 width = view->getRect().getWidth();
        const S32 height = view->getRect().getHeight();
        if (width != p.width || height != p.height)
        {
            message["width"] = width;
            message["height"] = height;
            p.width = width;
            p.height = height;
            any = true;
        }

        std::map<std::string, LLView*> named = p.mirror.named();
        LLSD widgets = p.mirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }

        if (!p.published)
        {
            // what is red: the panel's unported widgets, and the controls whose setting nothing applies here
            LLSD unported = LLSD::emptyMap();
            for (const auto& [name, what] : p.unported)
            {
                unported[name] = what;
            }
            for (const auto& [name, widget] : named)
            {
                LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(widget);
                LLControlVariable* control = ctrl ? ctrl->getControlVariable() : nullptr;
                if (control && !unported.has(name) && !cf::prefs::isSettingWired(control->getName()))
                {
                    unported[name] = "what applies the setting " + control->getName();
                }
            }
            message["unported"] = unported;
            any = true;
        }

        // the lists: their headers in the state, their rows in "list" (after the state)
        LLSD headers = LLSD::emptyMap();
        std::vector<LLSD> list_messages;
        for (const auto& [name, widget] : named)
        {
            LLScrollListCtrl* list = dynamic_cast<LLScrollListCtrl*>(widget);
            if (!list)
            {
                continue;
            }
            LLSD header = LLSD::emptyMap();
            header["visible"] = list->getVisible();
            header["enabled"] = list->getEnabled();
            std::string text = notation(header);
            if (p.headers[name] != text)
            {
                p.headers[name] = text;
                headers[name] = header;
            }

            LLSD selected;
            LLSD rows = rowsOf(list, selected);
            LLSD body = LLSD::emptyMap();
            body["rows"] = rows;
            body["selected"] = selected;
            text = notation(body);
            if (p.lists[name] != text)
            {
                p.lists[name] = text;
                LLSD m = LLSD::emptyMap();
                m["kind"] = "list";
                m["panel"] = p.key;
                m["list"] = name;
                m["rows"] = rows;
                m["selected"] = selected;
                list_messages.push_back(m);
            }
        }
        if (headers.size() > 0)
        {
            message["lists"] = headers;
            any = true;
        }
        if (any)
        {
            message["kind"] = "state";
            message["panel"] = p.key;
            cf::uimodel::publish(CHANNEL, message);
        }
        for (const LLSD& m : list_messages)
        {
            cf::uimodel::publish(CHANNEL, m);
        }
        p.published = true;
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        bind();
        for (Panel& p : sPanels)
        {
            flushPanel(p);
        }
    }

    void select(Panel& p, const LLSD& in)
    {
        LLScrollListCtrl* list = dynamic_cast<LLScrollListCtrl*>(p.mirror.find(in["list"].asString()));
        if (!list || !list->getVisible() || !list->getEnabled())
        {
            return;
        }
        list->deselectAllItems(true);
        std::vector<LLScrollListItem*> items = list->getAllData();
        for (LLSD::array_const_iterator it = in["ids"].beginArray(); it != in["ids"].endArray(); ++it)
        {
            const std::string id = it->asString();
            for (size_t i = 0; i < items.size(); ++i)
            {
                if (rowId(items[i], i) == id)
                {
                    if (items[i]->getUUID().notNull())
                    {
                        list->selectByID(items[i]->getUUID());
                    }
                    else
                    {
                        list->selectNthItem((S32)i);
                    }
                    break;
                }
            }
        }
        // LLScrollListCtrl commits a selection the user made (its commit callback: the presets' RowClick)
        list->onCommit();
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["pulldown"].asBoolean();
            sStatusBar = LLHandle<LLView>();    // bind again: everything is published anew
            for (Panel& p : sPanels)
            {
                forget(p);
            }
            return;
        }
        if (!sOwns)
        {
            return;
        }
        bind();
        Panel* p = panelOf(in["panel"].asString());
        LLView* view = p ? p->view.get() : nullptr;
        if (!view)
        {
            return;
        }
        if (action == "hover")
        {
            // LLPanelPulldown::onMouseEnter / onMouseLeave: the auto-close timer
            const S32 x = view->getRect().getWidth() / 2;
            const S32 y = view->getRect().getHeight() / 2;
            if (in["inside"].asBoolean())
            {
                view->onMouseEnter(x, y, MASK_NONE);
            }
            else
            {
                view->onMouseLeave(x, y, MASK_NONE);
            }
        }
        else if (action == "close")
        {
            // LLPopupView::handleMouseEvent (close_popups): removed from the popups, onTopLost hides it
            if (view->getVisible())
            {
                LLUI::getInstance()->removePopup(view);
            }
        }
        else if (action == "select")
        {
            select(*p, in);
        }
        else if (!p->mirror.handleAction(in))
        {
            LL_WARNS("UIModel") << "pulldown: unknown action " << action << LL_ENDL;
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

bool rendererOwnsPulldowns()
{
    return sOwns;
}
}
}
