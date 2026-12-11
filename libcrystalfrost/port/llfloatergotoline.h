/**
 * libcrystalfrost port of newview/llfloatergotoline.h, verbatim but for the renderer drawing it
 * (port/llfloatergotoline.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
/**
 * @file llfloatergotoline.h
 * @author MartinRJ
 * @brief LLFloaterGotoLine class definition
 *
 * $LicenseInfo:firstyear=2012&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2012, Linden Research, Inc.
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

#ifndef LL_LLFLOATERGOTOLINE_H
#define LL_LLFLOATERGOTOLINE_H

#include "llfloater.h"
#include "lllineeditor.h"
#include "llpreviewscript.h"
#include "cf_renderer_drawn.h"     // libcrystalfrost

class LLScriptEdCore;

class LLFloaterGotoLine : public LLFloater
{
public:
        LLFloaterGotoLine(LLScriptEdCore* editor_core);
        ~LLFloaterGotoLine();

        bool postBuild() override;
        static void show(LLScriptEdCore* editor_core);

        static void onBtnGoto(void* userdata);
        void handleBtnGoto();

        LLScriptEdCore* getEditorCore() { return mEditorCore; }
        static LLFloaterGotoLine* getInstance() { return sInstance; }

        bool hasAccelerators() const override;
        bool handleKeyHere(KEY key, MASK mask) override;

        // libcrystalfrost: the renderer draws it (port/cf_preview_model.h "tool_open", port/cf_renderer_drawn.h)
        void draw() override;
        CF_RENDERER_DRAWN_DECLS

private:

        LLScriptEdCore* mEditorCore;

        static LLFloaterGotoLine*       sInstance;

protected:
    LLLineEditor*           mGotoBox;
        void onGotoBoxCommit();
};

#endif  // LL_LLFLOATERGOTOLINE_H
