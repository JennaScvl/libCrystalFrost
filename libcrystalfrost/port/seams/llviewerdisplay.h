/**
 * libcrystalfrost seam standing in for newview/llviewerdisplay.h.
 *
 * gPostTeleportFinishKillObjectDelayTimer, which the FIRE-12004 attachment
 * fix in process_kill_object reads (Firestorm resets it in display() when a
 * teleport finishes; the session must do the same), and gProgressViewVisible
 * (see below).
 * No display()/render code exists here.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERDISPLAY_H
#define LL_LLVIEWERDISPLAY_H

#include "glm/mat4x4.hpp"
#include "llrect.h"

#include "llframetimer.h"

// llviewerdisplay.cpp: reset by update_tp_display() at TELEPORT_START_ARRIVAL (FIRE-12004)
extern LLFrameTimer gPostTeleportFinishKillObjectDelayTimer;

// llviewerdisplay.cpp, verbatim: the teleport screen's timers and the draw distance stepping after a teleport
extern LLFrameTimer gTeleportDisplayTimer;
extern LLFrameTimer gTeleportArrivalTimer;
extern F32          gSavedDrawDistance;
extern F32          gLastDrawDistanceStep;

// llviewerdisplay.cpp update_tp_display(), verbatim but for the marked cuts: the teleport state machine and the
// progress screen while gTeleportDisplay is set. The session's display() calls it where display() does.
void update_tp_display(bool minimized);
// llviewerdisplay.cpp display(), verbatim but for the marked cuts: <FS::Ansariel> Draw Distance stepping after a
// teleport (the session's display() runs it after update_tp_display(), as display() does).
void update_draw_distance_stepping();

// libcrystalfrost: stands in for gViewerWindow->getProgressView()->getVisible(), which LLViewerRegion::calcNewObjectCreationThrottle()
// reads (the login/teleport screen cancels the new-object creation throttle; NewObjectCreationThrottleDelayTime
// seconds after it hides, the throttle becomes NewObjectCreationThrottle). Firestorm shows the progress view from
// launch until login completes, so it starts true.
// The session sets it true at login and false once the agent has arrived (AgentMovementComplete), and true again
// at logout; during teleports LLViewerWindow::setShowProgress() sets it (port/cf_progress_model.cpp).
extern bool gProgressViewVisible;

// llviewerdisplay.cpp render_hud_attachments(), its zoom step (the rest draws: the HUD is the renderer's, which the
// render bridge describes, CF_EVENT_HUD). Each frame, from the session's display().
void update_hud_zoom();

// llviewerdisplay.cpp: whether the teleport screen is up (teleportCore / process_teleport_start set it,
// update_tp_display() clears it at TELEPORT_NONE)
extern bool gTeleportDisplay;

LLRect get_whole_screen_region();

// llviewerdisplay.cpp, verbatim (see the cuts): the camera's far clip each frame
void display_update_camera();
// llviewerdisplay.cpp, verbatim: the HUD's projection and modelview (HUD space -> GL eye space)
bool get_hud_matrices(const LLRect& screen_region, glm::mat4 &proj, glm::mat4 &model);
bool get_hud_matrices(glm::mat4 &proj, glm::mat4 &model);

#endif // LL_LLVIEWERDISPLAY_H
