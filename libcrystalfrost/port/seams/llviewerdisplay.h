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

extern LLFrameTimer gPostTeleportFinishKillObjectDelayTimer;

extern LLFrameTimer gTeleportDisplayTimer;
extern LLFrameTimer gTeleportArrivalTimer;
extern F32          gSavedDrawDistance;
extern F32          gLastDrawDistanceStep;

void update_tp_display(bool minimized);
void update_draw_distance_stepping();

extern bool gProgressViewVisible;

void update_hud_zoom();

extern bool gTeleportDisplay;

LLRect get_whole_screen_region();

void display_update_camera();
bool get_hud_matrices(const LLRect& screen_region, glm::mat4 &proj, glm::mat4 &model);
bool get_hud_matrices(glm::mat4 &proj, glm::mat4 &model);

#endif // LL_LLVIEWERDISPLAY_H
