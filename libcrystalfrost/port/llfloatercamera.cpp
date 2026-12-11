/**
 * @file llfloatercamera.cpp
 * @brief Container for camera control buttons (zoom, pan, orbit)
 * libcrystalfrost: only Firestorm's LLFloaterCamera::switchToPreset (and the clear_camera_tool it calls), verbatim but
 * for the marked cuts. The camera controls floater itself is not ported (port/seams/llfloatercamera.h).
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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

#include "llfloatercamera.h"

// Viewer includes
#include "llagent.h"
#include "llagentcamera.h"
#include "llpresetsmanager.h"
#include "llviewercontrol.h"
#include "lltoolmgr.h"
#include "lltoolfocus.h"
#include "llvoavatarself.h"

#include "rlvactions.h"

void clear_camera_tool()
{
    LLToolMgr* tool_mgr = LLToolMgr::getInstance();
    if (tool_mgr->usingTransientTool() &&
        tool_mgr->getCurrentTool() == LLToolCamera::getInstance())
    {
        tool_mgr->clearTransientTool();
    }
}

void LLFloaterCamera::switchToPreset(const std::string& name)
{
// [RLVa:KB] - @setcam family
    if (RlvActions::isCameraPresetLocked())
    {
        return;
    }
// [/RLVa:KB]

    // CF-CUT(UI): sFreeCamera = false; (the floater's free camera mode: never on here, see inFreeCameraMode)
    clear_camera_tool();
    if (PRESETS_REAR_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_REAR_VIEW);
    }
    else if (PRESETS_SIDE_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_GROUP_VIEW);
    }
    else if (PRESETS_FRONT_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_FRONT_VIEW);
    }
    // <FS:PP> Third Person Perspective camera
    else if (PRESETS_TPP_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_TPP_VIEW);
    }
    // </FS:PP>
    else
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_CUSTOM);
    }

    if (gSavedSettings.getString("PresetCameraActive") != name)
    {
        LLPresetsManager::getInstance()->loadPreset(PRESETS_CAMERA, name);
    }

    if (isAgentAvatarValid() && gAgentAvatarp->getParent())
    {
        LLQuaternion sit_rot = gSavedSettings.getQuaternion("AvatarSitRotation");
        if (sit_rot != LLQuaternion())
        {
            gAgent.rotate(~gAgent.getFrameAgent().getQuaternion());
            gAgent.rotate(sit_rot);
        }
        else
        {
            gAgentCamera.rotateToInitSitRot();
        }
    }
    gAgentCamera.resetCameraZoomFraction();

    // CF-CUT(UI): the camera floaters' preset selection (LLFloaterCamera::findInstance / findPhototoolsInstance:
    // updateItemsSelection, switchMode(CAMERA_CTRL_MODE_PRESETS)); the floaters are not ported
}
