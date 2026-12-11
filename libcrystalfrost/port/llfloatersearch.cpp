/**
 * libcrystalfrost port of newview/llfloatersearch.cpp: the "search" SLapp handler only (LLSearchHandler), verbatim
 * but for the renderer's search window. CF-CUT(UI): LLFloaterSearch.
 *
 * @file llfloatersearch.cpp
 * @brief Floater for Search (update 2025, preload)
 *
 * $LicenseInfo:firstyear=2011&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2011, Linden Research, Inc.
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
// CF-CUT(UI): #include "llfloatersearch.h" (LLFloaterSearch, the web search floater: Firestorm's "search" is FSFloaterSearch)
#include "llagent.h"
#include "llcommandhandler.h"
#include "llfloaterreg.h"
#include "llsdutil.h"
#include "cf_chat_model.h"      // libcrystalfrost: cf::chat::showWindow (the renderer's search window)

// support secondlife:///app/search/{CATEGORY}/{QUERY} SLapps
class LLSearchHandler : public LLCommandHandler {
    public:
        // requires trusted browser to trigger
        LLSearchHandler() : LLCommandHandler("search", UNTRUSTED_CLICK_ONLY) { }
        bool handle(const LLSD& tokens, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web) {
            const size_t parts = tokens.size();

            // get the (optional) category for the search
            std::string collection;
            if (parts > 0)
            {
                collection = tokens[0].asString();
            }

            // get the (optional) search string
            std::string search_text;
            if (parts > 1)
            {
                search_text = tokens[1].asString();
            }

            // open the search floater and perform the requested search
            // libcrystalfrost: LLFloaterReg::showInstance("search", ...) -> the renderer's search window (the floater
            // name "search" is FSFloaterSearch's, port/fsfloatersearch.cpp)
            cf::chat::showWindow("search", llsd::map("collection", collection,"query", search_text), false, true);
            return true;
        }
};
LLSearchHandler gSearchHandler;

// CF-CUT(UI): class LLFloaterSearch (the web search floater, LLFloaterWebContent); Firestorm's "search" floater is
//             FSFloaterSearch (port/fsfloatersearch.cpp)
