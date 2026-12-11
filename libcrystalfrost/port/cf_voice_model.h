/*
 * libcrystalfrost - the voice floaters as renderer-built Frost Glass windows.
 *
 * Firestorm's voice floaters stay the logic: they are real llui floaters built from their XUI by their own (ported)
 * classes and opened, refreshed and closed by Firestorm's own code:
 *   "fs_voice_controls"     FSFloaterVoiceControls (port/fsfloatervoicecontrols.cpp, floater_fs_voice_controls.xml):
 *                           the current voice channel's participants (FSParticipantList filling an LLAvatarList), the
 *                           agent's own row and speaking indicator, Leave Call. Opened by the toolbar's "voice"
 *                           command (Floater.ToggleOrBringToFront), the IM floater's voice button, and by
 *                           FSFloaterVoiceControls::updateSession() when a call connects.
 *   "floater_voice_volume"  LLFloaterVoiceVolume (port/llfloatervoicevolume.cpp, floater_voice_volume.xml): one
 *                           resident's voice volume and voice mute. Opened by a click on a speaking indicator
 *                           (LLOutputMonitorCtrl::handleMouseUp); an LLInspect, it closes itself 3.5 s after opening
 *                           unless the pointer is over it.
 *   "incoming_call"         LLIncomingCallDialog (port/llimview.cpp, floater_incoming_call.xml): a voice call
 *                           invitation (LLIMMgr::inviteToSession): Accept, Reject, Start IM. One instance per
 *                           invitation; the oldest visible one is mirrored. It answers itself (rejects) when its
 *                           lifetime runs out.
 *   "outgoing_call"         LLOutgoingCallDialog (port/llimview.cpp, floater_outgoing_call.xml, key OCD_KEY): the
 *                           call being placed, left or not answered (LLCallDialogManager shows it as the voice
 *                           channel's state changes): Cancel.
 * Once the renderer owns them ("own" on any of the channels), they draw muted and take no mouse; their draw-time logic still runs. The
 * renderer builds the same XUI with the compartment's llui layout, draws it and sends the user's input back.
 *
 * CHANNELS "voice_controls", "voice_volume", "incoming_call" and "outgoing_call", library -> renderer:
 *   "open"   {}  the floater became visible
 *   "close"  {}  the floater was hidden or closed
 *   "state"  (only what changed since the last one)
 *     title          the floater's title (FSFloaterVoiceControls::updateTitle: "Nearby Voice", "Call with ...")
 *     widgets        {<xui name>: {...}}  port/cf_view_mirror.h (the avatar list's own items are not in it)
 *     lists          voice_controls only: {speakers_list: {visible, comment}}  the list's visibility (RLVa
 *                    @shownearby hides it) and its "no items" text
 *     levels         voice_controls only: {<avatar id> | "speaking_indicator": level}  the speaking indicators'
 *                    images (LLVoiceClient::getPowerLevel, as LLOutputMonitorCtrl::draw picks them): 0 muted,
 *                    1 off, 2 on, 3..5 level 1..3; -1 the indicator is hidden. Only the changed ones.
 *   "list"   voice_controls only: {list: "speakers_list", rows: [{id, cols: {name}, color "#RRGGBBAA" (the name's
 *            style: LLAvatarListItem::setState, voice invited / joined / left), volume {visible, value} (the
 *            row's voice volume slider), profile (the profile button shows), indicator (the speaking indicator
 *            shows)}], selected: [ids]}  when the rows or the selection changed
 *
 * Renderer -> library ({"op":"model","channel":...,"action":...}):
 *   "own"    {owns: bool}  the renderer draws the voice floaters from now on (both channels)
 *   "close"  {}  the user closed the window: LLFloater::closeFloater
 *   "button" / "mouse" / "commit" / "edit" / "tab"  port/cf_view_mirror.h, by XUI name
 *   voice_controls:
 *   "select"       {list, ids}   the participants selected (LLFlatListView::selectItemByUUID; commits)
 *   "double_click" {list, row}   a participant double-clicked (LLAvatarListItem::handleDoubleClick)
 *   "row_volume"   {row, value}  a row's volume slider moved (LLAvatarListItem::onVolumeChange)
 *   "row_profile"  {row}         a row's profile button (LLAvatarListItem::onProfileBtnClick)
 *   "row_indicator"{row}         a row's speaking indicator clicked (LLOutputMonitorCtrl::handleMouseUp: opens the
 *                                voice volume floater)
 *   voice_volume:
 *   "hover"        {inside}      the pointer entered / left the window (LLInspect::handleHover / onMouseLeave)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_VOICE_MODEL_H
#define CF_VOICE_MODEL_H

namespace cf
{
    namespace voice_ui
    {
        // channels "voice_controls", "voice_volume", "incoming_call", "outgoing_call"
        // client/cf_ui.cpp: registers the channels.
        void init();

        // Whether the renderer draws the voice floaters (they then draw muted and take no mouse).
        bool rendererOwns();
    }
}

#endif // CF_VOICE_MODEL_H
