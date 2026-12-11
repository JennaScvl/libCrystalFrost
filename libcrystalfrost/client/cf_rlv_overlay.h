/**
 * libcrystalfrost: RLVa's @setoverlay for the renderer (cf_rlv_overlay_get_frame).
 *
 * Firestorm draws each RlvOverlayEffect in render_ui() (llviewerdisplay.cpp: after render_hud_elements(), before
 * render_hud_attachments(), while the agent has @setoverlay): its image over the world view, tinted and faded. Here
 * the effects' image, tint and alpha (tweens included) are published once a frame for the renderer, and their
 * images are acquired from the fetcher so the renderer gets them as CF_EVENT_TEXTURE. The touch blocking stays in
 * the library (RlvOverlayEffect::hitTest() in the pick, port/seams/llviewerwindow.cpp).
 * Network thread: publish(), reset(). getFrame(): any one reader thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include "libcrystalfrost.h"

namespace cf::textures
{
    class Fetcher;
}

namespace cf::rlv_overlay
{
    void setFetcher(cf::textures::Fetcher* fetcher);

    // llviewerdisplay.cpp render_ui(): LLVfxManager::runEffect(EVisualEffect::RlvOverlay) under @setoverlay
    void publish();

    // Session ended: the images are released and the renderer is told there is no overlay
    void reset();

    int32_t getFrame(cf_rlv_overlay_frame* out, uint32_t have_serial);

    // RLVa's login hold (RlvHandler::startLoginHold()): while it is on the renderer blanks the world and hides its UI,
    // as Kokua does until its first garbage collection. Atomic: set on the network thread, read from any thread.
    void setLoginHold(bool on);
    bool isLoginHold();
}
