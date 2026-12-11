/**
 * libcrystalfrost port of newview/llchatitemscontainerctrl.cpp: the "object" SLapp handler only (LLObjectHandler), verbatim
 * but for the renderer's world map. CF-CUT(UI): the chat toast panel.
 *
 * @file llchatitemscontainer.cpp
 * @brief chat history scrolling panel implementation
 *
 * $LicenseInfo:firstyear=2009&license=viewerlgpl$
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
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"
// CF-CUT(UI): #include "llchatitemscontainerctrl.h" (LLNearbyChatToastPanel, the nearby chat toasts: the renderer's)
#include "llcommandhandler.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llmutelist.h"
#include "llpanelblockedlist.h"
#include "lluri.h"
#include "llviewermenu.h"       // handle_zoom_to_object
#include "cf_world_map_model.h" // libcrystalfrost: cf::worldmap::showWindow (the renderer's world map)

// handle secondlife:///app/object/<ID>/inspect SLURLs
class LLObjectHandler : public LLCommandHandler
{
public:
    LLObjectHandler() : LLCommandHandler("object", UNTRUSTED_BLOCK) { }

    bool handle(const LLSD& params, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (params.size() < 2) return false;

        LLUUID object_id;
        if (!object_id.set(params[0], false))
        {
            return false;
        }

        const std::string verb = params[1].asString();

        if (verb == "inspect")
        {
            // libcrystalfrost: CF-PORT-NEXT(INSPECTORS): "inspect_object" is not registered, so this shows nothing yet
            LLFloaterReg::showInstance("inspect_object", LLSD().with("object_id", object_id));
            return true;
        }

        if (verb == "zoomin")
        {
            if (!handle_zoom_to_object(object_id) && params.size() > 2)
            {
                // zoom faled, show location
                // secondlife:///app/object/object_id/zoomin/{LOCATION}/{COORDS} SLapp
                const std::string region_name = LLURI::unescape(params[0].asString());
                S32 x = (params.size() > 1) ? params[1].asInteger() : 128;
                S32 y = (params.size() > 2) ? params[2].asInteger() : 128;
                S32 z = (params.size() > 3) ? params[3].asInteger() : 0;

                LLFloaterWorldMap::getInstance()->trackURL(region_name, x, y, z);
                cf::worldmap::showWindow(LLSD("center"), false); // libcrystalfrost: LLFloaterReg::showInstance("world_map", "center") -> the renderer's world map
            }
            return true;
        }
        if (verb == "block")
        {
            if (params.size() > 2)
            {
                const std::string object_name = LLURI::unescape(params[2].asString());
                LLMute mute(object_id, object_name, LLMute::OBJECT);
                LLMuteList::getInstance()->add(mute);
                LLPanelBlockedList::showPanelAndSelect(mute.mID);
            }
            return true;
        }
        if (verb == "unblock")
        {
            if (params.size() > 2)
            {
                const std::string object_name = params[2].asString();
                LLMute mute(object_id, object_name, LLMute::OBJECT);
                LLMuteList::getInstance()->remove(mute);
            }
            return true;
        }
        if (verb == "reportAbuse" && web == NULL)
        {
            // CF-PORT-NEXT(REPORTER): LLFloaterReporter::showFromObject(object_id, LLUUID::null); (the Report Abuse
            // floater is not ported)
            return true;
        }

        return false;
    }
};

LLObjectHandler gObjectHandler;

// CF-CUT(UI): LLNearbyChatToastPanel and the rest of the file (the nearby chat toasts are the renderer's)
