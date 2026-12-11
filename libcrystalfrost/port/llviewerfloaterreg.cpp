/**
 * libcrystalfrost port of newview/llviewerfloaterreg.cpp: the "openfloater" SLapp handler only (LLFloaterOpenHandler),
 * verbatim but for the renderer's windows. CF-CUT(UI): the registration (client/cf_ui.cpp).
 *
 * @file llviewerfloaterreg.cpp
 * @brief LLViewerFloaterReg class registers floaters used in the viewer
 *
 * $LicenseInfo:firstyear=2007&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"
// CF-CUT(UI): #include "llviewerfloaterreg.h" and the floater headers (LLViewerFloaterReg::registerFloaters is
//             client/cf_ui.cpp's registerFloaters(), for the floaters that are ported)
#include "llagent.h"
#include "llcommandhandler.h"
#include "llfloaterreg.h"
#include "lluri.h"
#include "cf_chat_model.h"      // libcrystalfrost: the renderer's windows

#include <algorithm>
#include <list>

namespace
{
    // libcrystalfrost: LLFloaterReg::showInstance(name, key) as the "Floater.Show" callback does it
    // (client/cf_ui.cpp routeChatFloaterCallbacks): the floaters the renderer draws open there, the others through
    // LLFloaterReg (a name that is not registered shows nothing, as in Firestorm)
    void cf_show_floater(const std::string& name, const LLSD& key)
    {
        if (cf::chat::isRendererWindow(name))
        {
            cf::chat::showWindow(name, key, false, true);
        }
        else
        {
            LLFloaterReg::showInstance(name, key);
        }
    }
}

// handle secondlife:///app/openfloater/{NAME} URLs
const std::string FLOATER_PROFILE("profile");
class LLFloaterOpenHandler : public LLCommandHandler
{
public:
    // requires trusted browser to trigger or an explicit click
    LLFloaterOpenHandler() : LLCommandHandler("openfloater", UNTRUSTED_THROTTLE) { }

    bool canHandleUntrusted(
        const LLSD& params,
        const LLSD& query_map,
        LLMediaCtrl* web,
        const std::string& nav_type) override
    {
        if (params.size() != 1)
        {
            return true; // will fail silently
        }

        std::string fl_name = params[0].asString();

        // External browsers explicitly ask user about opening links
        // so treat "external" same as "clicked" in this case,
        // despite it being treated as untrusted.
        if (nav_type == NAV_TYPE_CLICKED
            || nav_type == NAV_TYPE_EXTERNAL)
        {
            const std::list<std::string> blacklist_clicked = {
                "camera_presets",
                "delete_pref_preset",
                "forget_username",
                "gltf_asset_editor",
                "god_tools",
                "group_picker",
                "hud",
                "incoming_call",
                "linkreplace",
                "message_critical", // Modal!!! Login specific.
                "message_tos", // Modal!!! Login specific.
                "save_pref_preset",
                "save_camera_preset",
                "region_restarting",
                "outfit_snapshot",
                "upload_anim_bvh",
                "upload_anim_anim",
                "upload_image",
                "upload_model",
                "upload_script",
                "upload_sound",
                "bulk_upload",
                "legacy_search"
            };
            return std::find(blacklist_clicked.begin(), blacklist_clicked.end(), fl_name) == blacklist_clicked.end();
        }
        else
        {
            const std::list<std::string> blacklist_untrusted = {
                "360capture",
                "block_timers",
                "appearance",
                "associate_listing",
                "avatar_picker",
                "camera",
                "camera_presets",
                "change_item_thumbnail",
                "classified",
                "add_landmark",
                "delete_pref_preset",
                "env_fixed_environmentent_water",
                "env_fixed_environmentent_sky",
                "env_edit_extdaycycle",
                "font_test",
                "forget_username",
                "gltf_asset_editor",
                "god_tools",
                "group_picker",
                "hud",
                "incoming_call",
                "inventory_thumbnails_helper",
                "linkreplace",
                "mem_leaking",
                "marketplace_validation",
                "message_critical", // Modal!!! Login specific. If this is in use elsewhere, better to create a non modal variant
                "message_tos", // Modal!!! Login specific.
                "mute_object_by_name",
                "new_feature_notification",
                "publish_classified",
                "save_pref_preset",
                "save_camera_preset",
                "region_restarting",
                "script_debug",
                "script_debug_output",
                "sell_land",
                "outfit_snapshot",
                "upload_anim_bvh",
                "upload_anim_anim",
                "upload_image",
                "upload_model",
                "upload_script",
                "upload_sound",
                "bulk_upload",
                "slapp_test",
                "legacy_search"
            };
            return std::find(blacklist_untrusted.begin(), blacklist_untrusted.end(), fl_name) == blacklist_untrusted.end();
        }


        return true;
    }

    bool handle(
        const LLSD& params,
        const LLSD& query_map,
        const std::string& grid,
        LLMediaCtrl* web) override
    {
        if (params.size() != 1)
        {
            return false;
        }

        const std::string floater_name = LLURI::unescape(params[0].asString());
        // <FS:Zi> Support passing arguments to opened floater like secondlife:///app/openfloater/{NAME}?tab=msg&subtab=xyz
        //LLSD key;
        //if (floater_name == FLOATER_PROFILE)
        //{
        //    key["id"] = gAgentID;
        //}
        //LLFloaterReg::showInstance(floater_name, key);
        if (floater_name == FLOATER_PROFILE)
        {
            LLSD key;
            key["id"] = gAgentID;
            cf_show_floater(floater_name, key);  // libcrystalfrost: LLFloaterReg::showInstance(floater_name, key);
            return true;
        }
        cf_show_floater(floater_name, query_map);    // libcrystalfrost: LLFloaterReg::showInstance(floater_name, query_map);

        return true;
    }
};

LLFloaterOpenHandler gFloaterOpenHandler;

// CF-CUT(UI): LLViewerFloaterReg::registerFloaters (client/cf_ui.cpp registerFloaters() registers the ported floaters)
