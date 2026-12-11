/**
 * libcrystalfrost seam standing in for newview/llviewerdisplay.cpp
 * (see seams/llviewerdisplay.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewerdisplay.h"
#include "llagentcamera.h"
#include "llcriticaldamp.h"
#include "rlvlocks.h"
#include "llworld.h"
#include "llvoavatar.h"
#include "llmemory.h"
#include "glm/gtc/type_ptr.hpp"
#include "glm/gtc/matrix_transform.hpp"
#include "llrender.h"
#include "llviewerwindow.h"
#include "llviewercamera.h"
#include "llvoavatarself.h"
#include "llagent.h"
#include "fsdata.h"
#include "lltrans.h"
#include "llviewercontrol.h"

LLFrameTimer gPostTeleportFinishKillObjectDelayTimer;

// see seams/llviewerdisplay.h
bool gProgressViewVisible = true;

// llviewerdisplay.cpp: true while rendering reflection probe cube maps. libcrystalfrost never renders them,
// so it stays false (LLVOVolume and the pipeline seam test it as Firestorm does).
bool gCubeSnapshot = false;

// llviewerdisplay.cpp render_hud_attachments(), verbatim: the zoom
void update_hud_zoom()
{
    // clamp target zoom level to reasonable values
//  gAgentCamera.mHUDTargetZoom = llclamp(gAgentCamera.mHUDTargetZoom, 0.1f, 1.f);
// [RLVa:KB] - Checked: 2010-08-22 (RLVa-1.2.1a) | Modified: RLVa-1.0.0c
    gAgentCamera.mHUDTargetZoom = llclamp(gAgentCamera.mHUDTargetZoom, (!gRlvAttachmentLocks.hasLockedHUD()) ? 0.1f : 0.85f, 1.f);
// [/RLVa:KB]

    // smoothly interpolate current zoom level
    gAgentCamera.mHUDCurZoom = lerp(gAgentCamera.mHUDCurZoom, gAgentCamera.getAgentHUDTargetZoom(), LLSmoothInterpolation::getInterpolant(0.03f));
}

// llviewerdisplay.cpp
bool gTeleportDisplay = false;
LLFrameTimer gTeleportDisplayTimer;
LLFrameTimer gTeleportArrivalTimer;
// <FS:Ansariel> Draw Distance stepping; originally based on SpeedRez by Henri Beauchamp, licensed under LGPL
F32         gSavedDrawDistance = 0.0f;
F32         gLastDrawDistanceStep = 0.0f;

// This is how long the sim will try to teleport you before giving up.
constexpr F32 TELEPORT_EXPIRY = 15.0f;
// Additional time (in seconds) to wait per attachment
constexpr F32 TELEPORT_EXPIRY_PER_ATTACHMENT = 3.f;

// llviewerdisplay.cpp, verbatim but for the marked cuts (static there)
void update_tp_display(bool minimized)
{
    static LLCachedControl<F32> teleport_arrival_delay(gSavedSettings, "TeleportArrivalDelay");
    static LLCachedControl<F32> teleport_local_delay(gSavedSettings, "TeleportLocalDelay");

    // <FS:PP> Speed optimisation
    static LLCachedControl<bool> disable_teleport_screens(gSavedSettings, "FSDisableTeleportScreens");
    static LLCachedControl<bool> reset_camera_on_tp(gSavedSettings, "FSResetCameraOnTP");
    static LLCachedControl<LLVector3> nacl_ml_fov_values(gSavedSettings, "_NACL_MLFovValues");
    // </FS:PP>

    S32 attach_count = 0;
    if (isAgentAvatarValid())
    {
        attach_count = gAgentAvatarp->getAttachmentCount();
    }
    F32 teleport_save_time = TELEPORT_EXPIRY + TELEPORT_EXPIRY_PER_ATTACHMENT * attach_count;
    F32 teleport_elapsed = gTeleportDisplayTimer.getElapsedTimeF32();
    F32 teleport_percent = teleport_elapsed * (100.f / teleport_save_time);
    if (gAgent.getTeleportState() != LLAgent::TELEPORT_START && teleport_percent > 100.f)
    {
        // Give up.  Don't keep the UI locked forever.
        LL_WARNS("Teleport") << "Giving up on teleport. elapsed time " << teleport_elapsed << " exceeds max time " << teleport_save_time << LL_ENDL;
        gAgent.setTeleportState(LLAgent::TELEPORT_NONE);
        gAgent.setTeleportMessage(std::string());
    }

    // Make sure the TP progress panel gets hidden in case the viewer window
    // is minimized *during* a TP. HB
    if (minimized)
    {
        gViewerWindow->setShowProgress(false, false);
    }

    const std::string& message = gAgent.getTeleportMessage();
    switch (gAgent.getTeleportState())
    {
        case LLAgent::TELEPORT_PENDING:
        {
            gTeleportDisplayTimer.reset();
            const std::string& msg = LLAgent::sTeleportProgressMessages["pending"];
            if (!minimized)
            {
                // <FS:PP> Speed optimisation
                // gViewerWindow->setShowProgress(true, !gSavedSettings.getBOOL("FSDisableTeleportScreens"));
                gViewerWindow->setShowProgress(true, !disable_teleport_screens());
                // </FS:PP>
                gViewerWindow->setProgressPercent(llmin(teleport_percent, 0.0f));
                gViewerWindow->setProgressString(msg);
            }
            gAgent.setTeleportMessage(msg);
            break;
        }

        case LLAgent::TELEPORT_START:
        {
            // Transition to REQUESTED.  Viewer has sent some kind
            // of TeleportRequest to the source simulator

            // Reset view angle if in mouselook. Fixes camera angle getting stuck on teleport. -Zi
            if (gAgentCamera.cameraMouselook())
            {
                // If someone knows how to call "View.ZoomDefault" by hand, we should do that instead of
                // replicating the behavior here. -Zi
                LLViewerCamera::instance().setDefaultFOV(DEFAULT_FIELD_OF_VIEW);
                // <FS:PP> Speed optimisation
                // if (gSavedSettings.getBOOL("FSResetCameraOnTP"))
                if (reset_camera_on_tp())
                // </FS:PP>
                {
                    gSavedSettings.setF32("CameraAngle", LLViewerCamera::instance().getView()); // FS:LO Dont reset rightclick zoom when we teleport however. Fixes FIRE-6246.
                }
                // also, reset the marker for "currently zooming" in the mouselook zoom settings. -Zi
                // <FS:PP> Speed optimisation
                // LLVector3 vTemp = gSavedSettings.getVector3("_NACL_MLFovValues");
                LLVector3 vTemp = nacl_ml_fov_values();
                // </FS:PP>
                vTemp.mV[VZ] = 0.0f;
                gSavedSettings.setVector3("_NACL_MLFovValues", vTemp);
            }

            gTeleportDisplayTimer.reset();
            const std::string& msg = LLAgent::sTeleportProgressMessages["requesting"];
            LL_INFOS("Teleport") << "A teleport request has been sent, setting state to TELEPORT_REQUESTED" << LL_ENDL;
            gAgent.setTeleportState(LLAgent::TELEPORT_REQUESTED);
            gAgent.setTeleportMessage(msg);
            FSData::instance().selectNextMOTD();
            if (!minimized)
            {
                // <FS:PP> Speed optimisation
                // gViewerWindow->setShowProgress(true, !gSavedSettings.getBOOL("FSDisableTeleportScreens"));
                gViewerWindow->setShowProgress(true, !disable_teleport_screens());
                // </FS:PP>
                gViewerWindow->setProgressPercent(llmin(teleport_percent, 0.0f));
                gViewerWindow->setProgressString(msg);
                gViewerWindow->setProgressMessage(gAgent.mMOTD);
            }
            break;
        }

        case LLAgent::TELEPORT_REQUESTED:
            // Waiting for source simulator to respond
            if (!minimized)
            {
                gViewerWindow->setProgressPercent(llmin(teleport_percent, 37.5f));
                gViewerWindow->setProgressString(message);
            }
            break;

        case LLAgent::TELEPORT_MOVING:
            // Viewer has received destination location from source simulator
            if (!minimized)
            {
                gViewerWindow->setProgressPercent(llmin(teleport_percent, 75.f));
                gViewerWindow->setProgressString(message);
            }
            break;

        case LLAgent::TELEPORT_START_ARRIVAL:
            // Transition to ARRIVING.  Viewer has received avatar update, etc.,
            // from destination simulator
            gTeleportArrivalTimer.reset();
            LL_INFOS("Teleport") << "Changing state to TELEPORT_ARRIVING" << LL_ENDL;
            gAgent.setTeleportState(LLAgent::TELEPORT_ARRIVING);
            gAgent.setTeleportMessage(LLAgent::sTeleportProgressMessages["arriving"]);
            gAgent.sheduleTeleportIM();
            // CF-CUT(TEXTURES): gTextureList.mForceResetTextureStats = true; (texture priorities are the fetcher's)
            gAgentCamera.resetView(true, true);
            if (!minimized)
            {
                gViewerWindow->setProgressCancelButtonVisible(false, LLTrans::getString("Cancel"));
                gViewerWindow->setProgressPercent(75.f);
            }

            // <FS:Ansariel> FIRE-12004: Attachments getting lost on TP
            gPostTeleportFinishKillObjectDelayTimer.reset();
            break;

        case LLAgent::TELEPORT_ARRIVING:
        // Make the user wait while content "pre-caches"
        {
            F32 arrival_fraction = (gTeleportArrivalTimer.getElapsedTimeF32() / teleport_arrival_delay());
            if (arrival_fraction > 1.f)
            {
                arrival_fraction = 1.f;
                //LLFirstUse::useTeleport();
                LL_INFOS("Teleport") << "arrival_fraction is " << arrival_fraction << " changing state to TELEPORT_NONE" << LL_ENDL;
                gAgent.setTeleportState(LLAgent::TELEPORT_NONE);
            }
            if (!minimized)
            {
                gViewerWindow->setProgressCancelButtonVisible(false, LLTrans::getString("Cancel"));
                gViewerWindow->setProgressPercent(arrival_fraction * 25.f + 75.f);
                gViewerWindow->setProgressString(message);
            }
            break;
        }

        case LLAgent::TELEPORT_LOCAL:
        // Short delay when teleporting in the same sim (progress screen active but not shown - did not
        // fall-through from TELEPORT_START)
        {
            // <FS:CR> FIRE-8721 - Remove local teleport delay
            //if (gTeleportDisplayTimer.getElapsedTimeF32() > teleport_local_delay())
            // </FS:CR>
            {
                //LLFirstUse::useTeleport();
                LL_INFOS("Teleport") << "State is local and gTeleportDisplayTimer " << gTeleportDisplayTimer.getElapsedTimeF32()
                                     << " exceeds teleport_local_delete " << teleport_local_delay
                                     << "; setting state to TELEPORT_NONE"
                                     << LL_ENDL;
                gAgent.setTeleportState(LLAgent::TELEPORT_NONE);
            }
            break;
        }

        case LLAgent::TELEPORT_NONE:
            // No teleport in progress
            gViewerWindow->setShowProgress(false, false);
            gTeleportDisplay = false;
    }
}

// llviewerdisplay.cpp display(), verbatim but for the marked cuts
void update_draw_distance_stepping()
{
    // <FS::Ansariel> Draw Distance stepping; originally based on SpeedRez by Henri Beauchamp, licensed under LGPL
    // Progressively increase draw distance after TP when required.
    static LLCachedControl<F32> renderFarClip(gSavedSettings, "RenderFarClip");
    if (gSavedDrawDistance > 0.0f && gAgent.getTeleportState() == LLAgent::TELEPORT_NONE)
    {
        if (gLastDrawDistanceStep != renderFarClip())
        {
            // CF-CUT(UI): LLPresetsManager::instance().setIsDrawDistanceSteppingActive(false);
            gSavedDrawDistance = 0.0f;
            gLastDrawDistanceStep = 0.0f;
            gSavedSettings.setF32("FSSavedRenderFarClip", 0.0f);
        }

        if (gTeleportArrivalTimer.getElapsedTimeF32() >=
            (F32)gSavedSettings.getU32("FSRenderFarClipSteppingInterval"))
        {
            gTeleportArrivalTimer.reset();
            F32 current = gSavedSettings.getF32("RenderFarClip");
            if (gSavedDrawDistance > current)
            {
                current *= 2.0f;
                if (current > gSavedDrawDistance)
                {
                    current = gSavedDrawDistance;
                }
                gSavedSettings.setF32("RenderFarClip", current);
                gLastDrawDistanceStep = current;
            }
            if (current >= gSavedDrawDistance)
            {
                // CF-CUT(UI): LLPresetsManager::instance().setIsDrawDistanceSteppingActive(false);
                gSavedDrawDistance = 0.0f;
                gLastDrawDistanceStep = 0.0f;
                gSavedSettings.setF32("FSSavedRenderFarClip", 0.0f);
            }
        }
    }
    // </FS::Ansariel>
}

// llviewerdisplay.cpp, verbatim
LLRect get_whole_screen_region()
{
    // <FS:Ansariel> Factor out calls to getInstance
    LLViewerCamera& camera = LLViewerCamera::instance();

    LLRect whole_screen = gViewerWindow->getWorldViewRectScaled();

    // apply camera zoom transform (for high res screenshots)
    F32 zoom_factor = camera.getZoomFactor(); // <FS:Ansariel> Factor out calls to getInstance
    S16 sub_region = camera.getZoomSubRegion(); // <FS:Ansariel> Factor out calls to getInstance
    if (zoom_factor > 1.f)
    {
        S32 num_horizontal_tiles = llceil(zoom_factor);
        S32 tile_width = ll_round((F32)gViewerWindow->getWorldViewWidthScaled() / zoom_factor);
        S32 tile_height = ll_round((F32)gViewerWindow->getWorldViewHeightScaled() / zoom_factor);
        int tile_y = sub_region / num_horizontal_tiles;
        int tile_x = sub_region - (tile_y * num_horizontal_tiles);

        whole_screen.setLeftTopAndSize(tile_x * tile_width, gViewerWindow->getWorldViewHeightScaled() - (tile_y * tile_height), tile_width, tile_height);
    }
    return whole_screen;
}

bool get_hud_matrices(const LLRect& screen_region, glm::mat4 &proj, glm::mat4&model)
{
    if (isAgentAvatarValid() && gAgentAvatarp->hasHUDAttachment())
    {
        F32 zoom_level = gAgentCamera.mHUDCurZoom;
        LLBBox hud_bbox = gAgentAvatarp->getHUDBBox();

        F32 hud_depth = llmax(1.f, hud_bbox.getExtentLocal().mV[VX] * 1.1f);

        // <FS:Ansariel> Factor out calls to getInstance
        //proj = glm::ortho(-0.5f * LLViewerCamera::getInstance()->getAspect(), 0.5f * LLViewerCamera::getInstance()->getAspect(), -0.5f, 0.5f, 0.f, hud_depth);
        //proj[2][2] = -0.01f;

        F32 aspect_ratio = LLViewerCamera::getInstance()->getAspect();
        proj = glm::ortho(-0.5f * aspect_ratio, 0.5f * aspect_ratio, -0.5f, 0.5f, 0.f, hud_depth);
        proj[2][2] = -0.01f;
        // <//FS:Ansariel> Factor out calls to getInstance

        F32 scale_x = (F32)gViewerWindow->getWorldViewWidthScaled() / (F32)screen_region.getWidth();
        F32 scale_y = (F32)gViewerWindow->getWorldViewHeightScaled() / (F32)screen_region.getHeight();

        glm::mat4 mat = glm::identity<glm::mat4>();
        mat = glm::translate(mat,
            glm::vec3(clamp_rescale((F32)(screen_region.getCenterX() - screen_region.mLeft), 0.f, (F32)gViewerWindow->getWorldViewWidthScaled(), 0.5f * scale_x * aspect_ratio, -0.5f * scale_x * aspect_ratio),
                clamp_rescale((F32)(screen_region.getCenterY() - screen_region.mBottom), 0.f, (F32)gViewerWindow->getWorldViewHeightScaled(), 0.5f * scale_y, -0.5f * scale_y),
                0.f));
        mat = glm::scale(mat, glm::vec3(scale_x, scale_y, 1.f));
        proj *= mat;

        glm::mat4 tmp_model = glm::make_mat4(OGL_TO_CFR_ROTATION);
        mat = glm::identity<glm::mat4>();
        mat = glm::translate(mat, glm::vec3(-hud_bbox.getCenterLocal().mV[VX] + (hud_depth * 0.5f), 0.f, 0.f));
        mat = glm::scale(mat, glm::vec3(zoom_level));
        tmp_model *= mat;
        model = tmp_model;

        return true;
    }
    else
    {
        return false;
    }
}

bool get_hud_matrices(glm::mat4 &proj, glm::mat4&model)
{
    LLRect whole_screen = get_whole_screen_region();
    return get_hud_matrices(whole_screen, proj, model);
}

// llviewerdisplay.cpp, verbatim (see the cuts)
void display_update_camera()
{
    LL_PROFILE_ZONE_NAMED_CATEGORY_DISPLAY("Update Camera");
    // TODO: cut draw distance down if customizing avatar?
    // TODO: cut draw distance on per-parcel basis?

    // Cut draw distance in half when customizing avatar,
    // but on the viewer only.
    F32 final_far = gAgentCamera.mDrawDistance;
    // <FS:TJ> [FIRE-35748] Only enable the LL Draw Distance VRAM optimization when the setting is enabled
    static LLCachedControl<bool> use_vram_optimization(gSavedSettings, "FSDrawDistanceVRAMOptimization", false);
    // </FS:TJ>
    // CF-CUT(GL): if (gCubeSnapshot) the reflection probes' draw distance (no cube snapshots here)
    if (CAMERA_MODE_CUSTOMIZE_AVATAR == gAgentCamera.getCameraMode())
    {
        final_far *= 0.5f;
    }
    // When system memory is critically low or recovering, shrink draw distance.
    // <FS:TJ> [FIRE-35748] Only enable the LL Draw Distance VRAM optimization when the setting is enabled
    //else if (const F32 mem_factor = LLMemory::getSystemMemoryBudgetFactor(); mem_factor > 1.f)
    else if (const F32 mem_factor = LLMemory::getSystemMemoryBudgetFactor(); use_vram_optimization && mem_factor > 1.f)
    {
        final_far = llmax(32.f, final_far / mem_factor);
    }
// <FS:CR> Aurora sim
    // CF-CUT(MISC): LLWorld::getLockedDrawDistance() (OpenSim's locked draw distance)
// </FS:CR> Aurora sim
    LLViewerCamera::getInstance()->setFar(final_far);
    LLVOAvatar::sRenderDistance = llclamp(final_far, 16.f, 256.f);
    // CF-CUT(GL): gViewerWindow->setup3DRender();

    // CF-PORT-NEXT(TERRAIN): if (!gCubeSnapshot) LLWorld::getInstance()->setLandFarClip(final_far); (the land's far
    // clip: the terrain is the renderer's)
}
