/*
 * libcrystalfrost - the build floater's model: the channel "build" (port/cf_build_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_build_model.h"

#include "cf_dnd_model.h"
#include "cf_folder_rows.h"
#include "cf_popup_mirror.h"
#include "cf_prefs_unwired.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llcolorswatch.h"
#include "llcontrol.h"
#include "llfloatertools.h"
#include "llfolderview.h"
#include "lltabcontainer.h"
#include "llpanelobjectinventory.h"
#include "lltexturectrl.h"
#include "lluictrl.h"

#include <map>
#include <string>

namespace cf
{
namespace build
{
const std::string CHANNEL = "build";

namespace
{
    bool sOwns = false;
    cf::mirror::ViewMirror sMirror;
    LLHandle<LLFloater> sFloater;
    bool sPublished = false;    // the first "state" went out (with "unported")
    bool sVisible = false;      // as last published ("open" / "close")
    std::string sTitle;
    S32 sWidth = -1;
    S32 sHeight = -1;
    cf::folder_rows::Publisher sContents;   // the Content tab's list
    cf::popups::Mirror sPopups(CHANNEL);    // its right-click menu
    std::string sContentsStatus;
    const char* CONTENTS = "contents_inventory";
    // CF-DEVIATION: Firestorm's tab picks since the last "pick" (cf_build_model.h); kept across rebinding (FSPanelFace's
    // postBuild picks happen while the floater is built)
    LLSD sPicks = LLSD::emptyMap();

    void notePick(const char* key, const std::string& value)
    {
        sPicks[key] = value;
    }

    // The renderer's shown tab becomes the library's record of it: selecting it runs the container's commit callback
    // (FSPanelFace's onMatTabChange...) as a click on it did in Firestorm.
    void selectRecord(LLFloater* floater, const char* container, const std::string& panel)
    {
        LLTabContainer* tabs = floater->findChild<LLTabContainer>(container);
        if (tabs && !panel.empty() && tabs->getCurrentPanel() != tabs->getPanelByName(panel))
        {
            tabs->selectTabByName(panel);
        }
    }

    LLPanelObjectInventory* contentsOf(LLFloater* floater)
    {
        return floater ? floater->findChild<LLPanelObjectInventory>(CONTENTS) : nullptr;
    }

    // The widgets whose targets are not ported (CF-PORT-NEXT in the floater's and its panels' ports): drawn red.
    const char* MEDIA = "media on a prim (LLViewerMedia)";
    const char* MATERIAL_EDITOR = "the material editor";
    const std::map<std::string, std::string> UNPORTED = {
        // CF-PORT-NEXT(UI): the bulk permissions floater (LLFloaterBulkPermission) is not registered yet
        { "button permissions", "the bulk permissions window" },
        // the Texture tab's media section: add_media / delete_media / media_info are ported (FSPanelFace + the C#
        // media half, unity/Runtime/Media/LLPanelFaceMedia.cs)
        // CF-PORT-NEXT(MEDIA): the media title browser (LLMediaCtrl) and the media auto-align (textureHasMedia)
        { "title_media", MEDIA },
        { "button align", MEDIA },
        // CF-PORT-NEXT(MATERIALS-EDIT)
        { "edit_selected_pbr", MATERIAL_EDITOR },
    };

    void forget()
    {
        sMirror.setRoot(nullptr);
        sFloater = LLHandle<LLFloater>();
        sPublished = false;
        sVisible = false;
        sTitle.clear();
        sWidth = sHeight = -1;
        sContents.reset();
        sContentsStatus.clear();
    }

    // The floater is LLFloaterReg's single "build" instance (gFloaterTools): bound again whenever it is a new one.
    LLFloater* bind()
    {
        LLFloater* floater = gFloaterTools;
        if (sFloater.get() != floater)
        {
            forget();
            if (floater)
            {
                sFloater = floater->getHandle();
                // the texture panel's per-map buttons share names ("flipTextureScaleMU" x5...): numbered
                sMirror.setUniqueNames(true);
                // the General tab's creator / owner / last owner are SLURLs llui shows as names
                sMirror.setDisplayText(true);
                // the Content tab's folder view is published as "contents" rows
                sMirror.setSkip([](LLView* view) { return view->getParent() && dynamic_cast<LLPanelObjectInventory*>(view->getParent()); });
                sMirror.setRoot(floater);
            }
        }
        return floater;
    }

    LLSD unportedOf()
    {
        LLSD unported = LLSD::emptyMap();
        for (const auto& [name, view] : sMirror.named())
        {
            auto known = UNPORTED.find(name);
            if (known != UNPORTED.end())
            {
                unported[name] = known->second;
                continue;
            }
            LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(view);
            LLControlVariable* control = ctrl ? ctrl->getControlVariable() : nullptr;
            if (control && !cf::prefs::isSettingWired(control->getName()))
            {
                unported[name] = "what applies the setting " + control->getName();
            }
        }
        return unported;
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        sPopups.flush();
        LLFloater* floater = bind();
        const bool visible = floater && floater->getVisible() && !floater->isMinimized();
        if (!visible)
        {
            if (sVisible)
            {
                sVisible = false;
                LLSD close = LLSD::emptyMap();
                close["kind"] = "close";
                cf::uimodel::publish(CHANNEL, close);
            }
            // a hidden floater publishes nothing more until it shows again
            return;
        }
        if (!sVisible)
        {
            sVisible = true;
            LLSD open = LLSD::emptyMap();
            open["kind"] = "open";
            cf::uimodel::publish(CHANNEL, open);
        }

        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = floater->getCurrentTitle();
        if (!sPublished || title != sTitle)
        {
            sTitle = title;
            message["title"] = title;
            any = true;
        }
        const S32 width = floater->getRect().getWidth();
        const S32 height = floater->getRect().getHeight();
        if (width != sWidth || height != sHeight)
        {
            sWidth = width;
            sHeight = height;
            message["width"] = width;
            message["height"] = height;
            any = true;
        }
        LLSD widgets = sMirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        if (LLPanelObjectInventory* contents = contentsOf(floater))
        {
            LLFolderView* root = contents->getRootFolder();
            const std::string status = contents->fsStatusText();
            LLSD rows = root && contents->isInVisibleChain() ? sContents.changed(root, nullptr) : LLSD();
            if (!root)
            {
                sContents.reset();
            }
            if (rows.isDefined() || status != sContentsStatus || !sPublished)
            {
                sContentsStatus = status;
                if (!rows.isDefined())
                {
                    std::string ignored;
                    rows = root ? cf::folder_rows::rowsOf(root, nullptr, ignored) : LLSD::emptyMap();
                    if (!root)
                    {
                        rows["rows"] = LLSD::emptyArray();
                    }
                }
                LLSD st = LLSD::emptyMap();
                st["visible"] = !status.empty();
                st["text"] = status;
                rows["status"] = st;
                message["contents"] = rows;
                any = true;
            }
        }
        if (!sPublished)
        {
            message["unported"] = unportedOf();
            any = true;
        }
        if (any)
        {
            message["kind"] = "state";
            cf::uimodel::publish(CHANNEL, message);
        }
        sPublished = true;
        if (sPicks.size() > 0)
        {
            LLSD pick = sPicks;
            pick["kind"] = "pick";
            sPicks = LLSD::emptyMap();
            cf::uimodel::publish(CHANNEL, pick);
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["build"].asBoolean();
            forget();   // bind again: everything is published anew
            return;
        }
        if (!sOwns)
        {
            return;
        }
        LLFloater* floater = bind();
        if (!floater)
        {
            return;
        }
        if (sPopups.handleAction(in))
        {
            return;
        }
        if (action == "close")
        {
            // the window's close button: LLFloater's close button (LLFloater::onClickClose)
            floater->closeFloater();
        }
        else if (action == "info_panel_shown")
        {
            selectRecord(floater, "Object Info Tabs", in["panel"].asString());
        }
        else if (action == "material_type")
        {
            selectRecord(floater, "tabs_material_type", "panel_material_type_" + in["type"].asString());
        }
        else if (action == "mat_channel")
        {
            selectRecord(floater, "tabs_blinn_phong_uvs", "panel_blinn_phong_" + in["channel"].asString());
        }
        else if (action == "pbr_channel")
        {
            selectRecord(floater, "tabs_pbr_transforms", "panel_pbr_transforms_" + in["channel"].asString());
        }
        else if (action == "contents_mouse")
        {
            LLPanelObjectInventory* contents = contentsOf(floater);
            if (contents && contents->getRootFolder())
            {
                sPopups.capture();
                cf::folder_rows::mouse(contents->getRootFolder(), in);
                sPopups.adopt();
            }
        }
        else if (!sMirror.handleAction(in))
        {
            LL_WARNS("UIModel") << "build: unknown action " << action << LL_ENDL;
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
    // port/cf_dnd_model.h: {channel: "build", name}: the Content tab's list ("contents_inventory": its folder view),
    // or a widget by its published name (the texture and material swatches take textures and materials)
    cf::dnd::registerResolver(CHANNEL, [](const LLSD& target) -> LLView*
    {
        LLFloater* floater = sOwns ? bind() : nullptr;
        if (!floater || !floater->getVisible())
        {
            return nullptr;
        }
        const std::string name = target["name"].asString();
        if (name == CONTENTS)
        {
            LLPanelObjectInventory* contents = contentsOf(floater);
            return contents ? contents->getRootFolder() : nullptr;
        }
        return sMirror.find(name);
    });
}

bool rendererOwnsBuildFloater()
{
    return sOwns;
}

void noteOpenedOn(const std::string& panel)     { notePick("focus", panel); }
void noteMaterialType(const std::string& type)  { notePick("material_type", type); }
void noteMatChannel(const std::string& channel) { notePick("mat_channel", channel); }
void notePBRChannel(const std::string& channel) { notePick("pbr_channel", channel); }
}
}
