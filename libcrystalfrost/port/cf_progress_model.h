/*
 * libcrystalfrost - the progress screen (LLProgressView, panel_progress.xml: login, teleport, logout) as renderer-built
 * Frost Glass UI.
 *
 * Firestorm drives LLProgressView through LLViewerWindow (setShowProgress / setProgressString / setProgressPercent /
 * setProgressMessage / setProgressCancelButtonVisible); those keep their Firestorm call sites and are defined in
 * cf_progress_model.cpp, which keeps the view's state and publishes it on the channel "progress".
 *
 * CHANNEL "progress" (library -> renderer), whenever anything changed:
 *   "state"  {view: {visible, fade ("in": LLProgressView::fade(true), alpha 0 -> 1 over FADE_TO_WORLD_TIME = 1 s;
 *                    "out": the fade to the world, alpha 1 -> 0, after which visible turns false; ""), text
 *                    (progress_text), percent (login_progress_bar, 0..100), message (message_text), title
 *                    (title_text: LLAppViewer::getSecondLifeTitle), cancel_visible, cancel_enabled, cancel_label},
 *             mini: {visible, text, percent, cancel_visible, cancel_enabled, cancel_label}}
 *            mini is LLProgressViewMini (panel_progress_mini.xml), shown when Firestorm asks for a progress that is
 *            not fullscreen. The full view's backdrop is drawStartTexture's black at the fade's alpha (the start
 *            texture, the last location's snapshot, is not ported).
 *
 * Renderer -> library ({"op":"model","channel":"progress","action":...}):
 *   "own"    the state is published again
 *   "cancel" {mini: bool}  LLProgressView / LLProgressViewMini::onCancelButtonClicked (gAgent.teleportCancel)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PROGRESS_MODEL_H
#define CF_PROGRESS_MODEL_H

namespace cf
{
    namespace progress
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Logout / session end.
        void reset();
        // gViewerWindow->getProgressView()->setVisible(show) (llstartup.cpp STATE_LOGIN_CONFIRM_NOTIFICATON hides
        // it at once, no fade)
        void setViewVisible(bool show);
    }
}

#endif // CF_PROGRESS_MODEL_H
