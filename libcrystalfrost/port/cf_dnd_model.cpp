/*
 * libcrystalfrost - drag and drop driven by the renderer: the channel "dnd" (port/cf_dnd_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_dnd_model.h"

#include "cf_ui_model.h"
#include "llinventorymodel.h"
#include "llinventoryicon.h"
#include "lltooldraganddrop.h"
#include "llview.h"
#include "llviewerinventory.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include <map>

namespace cf
{
namespace dnd
{
namespace
{
    const char* CHANNEL = "dnd";

    std::map<std::string, resolver_t>& resolvers()
    {
        static std::map<std::string, resolver_t> sResolvers;
        return sResolvers;
    }

    std::map<std::string, point_resolver_t>& pointResolvers()
    {
        static std::map<std::string, point_resolver_t> sResolvers;
        return sResolvers;
    }

    std::string sLast;      // notation of the last "state"

    // A drop target in a window whose logic is the renderer's own (a Unity window over the C# inventory mirror: the
    // colour / texture pickers): the renderer decides the acceptance from the cargo itself and applies the drop; the
    // tool only shows that acceptance (cursor, message) and ends the drag on release.
    class RendererLocalTarget : public LLView
    {
    public:
        RendererLocalTarget() : LLView(LLView::Params()) {}

        bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
                               EAcceptance* accept, std::string& tooltip_msg) override
        {
            *accept = mAccept;
            if (!mTooltip.empty())
            {
                tooltip_msg = mTooltip;
            }
            return true;
        }

        EAcceptance mAccept = ACCEPT_NO;
        std::string mTooltip;
    };

    RendererLocalTarget* localTarget()
    {
        static RendererLocalTarget* sTarget = new RendererLocalTarget();
        return sTarget;
    }

    LLToolDragAndDrop* tool()
    {
        return LLToolDragAndDrop::instanceExists() ? LLToolDragAndDrop::getInstance() : nullptr;
    }

    // The renderer's window pixels as llui's (LLViewerWindow: GL coordinates are the window's over the display scale)
    void windowToGL(const LLSD& target, S32& x, S32& y)
    {
        LLVector2 scale = gViewerWindow ? gViewerWindow->getDisplayScale() : LLVector2(1.f, 1.f);
        x = ll_round((F32)target["x"].asReal() / llmax(scale.mV[VX], 0.01f));
        y = ll_round((F32)target["y"].asReal() / llmax(scale.mV[VY], 0.01f));
    }

    // Aims the tool at the target; x, y get the point in screen (GL) coordinates the tool works with.
    bool aim(LLToolDragAndDrop* dnd, const LLSD& target, S32& x, S32& y)
    {
        const std::string kind = target["kind"].asString();
        if (kind == "window")
        {
            dnd->fsSetTarget(LLToolDragAndDrop::CF_TARGET_WINDOW);
            windowToGL(target, x, y);
            return true;
        }
        if (kind == "local")
        {
            RendererLocalTarget* view = localTarget();
            const S32 accept = target["accept"].asInteger();
            view->mAccept = (accept >= (S32)ACCEPT_POSTPONED && accept <= (S32)ACCEPT_YES_MULTI) ? (EAcceptance)accept : ACCEPT_NO;
            view->mTooltip = target["tooltip"].asString();
            x = 0;
            y = 0;
            dnd->fsSetTarget(LLToolDragAndDrop::CF_TARGET_VIEW, view);
            return true;
        }
        if (kind == "view")
        {
            auto pit = pointResolvers().find(target["channel"].asString());
            if (pit != pointResolvers().end())
            {
                S32 local_x = target["x"].asInteger();
                S32 local_y = target["y"].asInteger();
                if (LLView* view = pit->second(target, local_x, local_y))
                {
                    view->localPointToScreen(local_x, local_y, &x, &y);
                    dnd->fsSetTarget(LLToolDragAndDrop::CF_TARGET_VIEW, view);
                    return true;
                }
                dnd->fsSetTarget(LLToolDragAndDrop::CF_TARGET_NONE);
                x = 0;
                y = 0;
                return true;
            }
            auto it = resolvers().find(target["channel"].asString());
            LLView* view = it != resolvers().end() ? it->second(target) : nullptr;
            if (view)
            {
                // the tool goes back to the view's coordinates (top_view->screenPointToLocal)
                view->localPointToScreen(target["x"].asInteger(), target["y"].asInteger(), &x, &y);
                dnd->fsSetTarget(LLToolDragAndDrop::CF_TARGET_VIEW, view);
                return true;
            }
        }
        dnd->fsSetTarget(LLToolDragAndDrop::CF_TARGET_NONE);
        x = 0;
        y = 0;
        return true;
    }

    LLSD cargoOf(LLToolDragAndDrop* dnd)
    {
        LLSD cargo = LLSD::emptyMap();
        const uuid_vec_t& ids = dnd->fsCargoIDs();
        cargo["count"] = (S32)dnd->getCargoCount();
        // the cargo's inventory ids (a renderer-local target decides from them: "local" above)
        LLSD all = LLSD::emptyArray();
        for (const LLUUID& id : ids)
        {
            all.append(id);
        }
        cargo["ids"] = all;
        if (!ids.empty())
        {
            if (LLViewerInventoryItem* item = gInventory.getItem(ids[0]))
            {
                cargo["label"] = item->getName();
                cargo["icon"] = LLInventoryIcon::getIconName(item->getType(), item->getInventoryType(), item->getFlags(), false);
            }
            else if (LLViewerInventoryCategory* cat = gInventory.getCategory(ids[0]))
            {
                cargo["label"] = cat->getName();
                cargo["icon"] = LLInventoryIcon::getIconName(LLAssetType::AT_CATEGORY, LLInventoryType::IT_CATEGORY);
            }
        }
        return cargo;
    }

    void flush()
    {
        LLToolDragAndDrop* dnd = tool();
        const bool active = dnd && dnd->fsIsDragging();
        LLSD m = LLSD::emptyMap();
        m["active"] = active;
        if (active)
        {
            m["accept"] = (S32)dnd->getLastAccept();
            m["cursor"] = gViewerWindow && gViewerWindow->getWindow() ? (S32)gViewerWindow->getWindow()->getCursor() : 0;
            m["tooltip"] = dnd->fsToolTipMsg();
            m["cargo"] = cargoOf(dnd);
        }
        std::string notation = ll_pretty_print_sd(m);
        if (notation == sLast)
        {
            return;
        }
        sLast = notation;
        m["kind"] = "state";
        cf::uimodel::publish(CHANNEL, m);
    }

    void onAction(const LLSD& in)
    {
        LLToolDragAndDrop* dnd = tool();
        if (!dnd || !dnd->fsIsDragging())
        {
            return;
        }
        const std::string action = in["action"].asString();
        const MASK mask = (MASK)in["mask"].asInteger();
        if (action == "hover" || action == "drop")
        {
            S32 x = 0, y = 0;
            aim(dnd, in["target"], x, y);
            if (action == "hover")
            {
                dnd->handleHover(x, y, mask);
            }
            else
            {
                dnd->handleMouseUp(x, y, mask);
            }
        }
        else if (action == "cancel")
        {
            dnd->endDrag();
        }
        else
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
    initGiveTargets();
}

void registerPointResolver(const std::string& channel, point_resolver_t resolver)
{
    pointResolvers()[channel] = std::move(resolver);
}

void registerResolver(const std::string& channel, resolver_t resolver)
{
    resolvers()[channel] = std::move(resolver);
}
}
}
