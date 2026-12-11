/*
 * libcrystalfrost - the teleport bridge (API 65): Firestorm's teleport system runs in C# (unity/Runtime/Teleport);
 * this is the native half it talks to.
 *
 * What stays native: the teleport STATE (LLAgent::mTeleportState, gTeleportDisplay, gTeleportDisplayTimer), the region
 * handoff (enableCircuit, addRegion, UseCircuitCode, send_complete_agent_movement, setSeedCapability),
 * process_agent_movement_complete, process_crossed_region and the SLURL dispatcher. Everything else Firestorm's teleport
 * code did natively is an op the C# asks for, run here on the library thread exactly as Firestorm's line did.
 *
 * Native -> C#:
 *   cf_agent_snapshot      the agent / region / settings / RLVa state the C# reads (republished on change)
 *   cf_teleport_poll_request  what native callers asked (LLAgent::teleportVia* and friends are seams that enqueue,
 *                          see port/seams/llagent.cpp) and native events the C# reacts to:
 *     {"op":"landmark","asset","landmark_pos_global"?}        teleportViaLandmark (the position when the landmark
 *                                                             asset is already loaded, for doTeleportViaLandmark)
 *     {"op":"home"}                                           teleportHome / teleportViaLandmark(null)
 *     {"op":"lure","lure_id","godlike"}                       teleportViaLure
 *     {"op":"location","pos_global","force_tp","rlv_tpto","rlv_current_object"}   teleportViaLocation
 *     {"op":"location_look_at","pos_global","look_at","camera_at","force_tp","rlv_tpto","rlv_current_object"}
 *                                                             teleportViaLocationLookAt (camera_at: the camera's at
 *                                                             axis when the caller passed a zero look_at)
 *        force_tp = RlvUtil::isForceTp(), rlv_tpto = the RLVa command running is @tpto, rlv_current_object =
 *        gRlvHandler.getCurrentObject(): all only valid at the call, so captured then.
 *     {"op":"cancel"} {"op":"restart_failed"} {"op":"clear"}  teleportCancel / restartFailedTeleportRequest /
 *                                                             clearTeleportRequest
 *     {"op":"cleanup"}                                        LLAgent::cleanup()'s teleport part (logout):
 *                                                             mTeleportRequest = NULL; mTeleportCanceled = NULL;
 *     {"op":"teleport_finished"} {"op":"teleport_failed"}     LLViewerParcelMgr's teleport finished / failed signals
 *                                                             (LLAgent::handleTeleportFinished / Failed)
 *     {"op":"slurl_result","request_id","slurl"}              the answer to the slurl_from_pos_global op
 *   cf_msg_poll            subscribed messages, and the lure dialogs llimprocessing.cpp forwards
 *
 * C# -> native: cf_teleport_publish_status (status reads below), cf_msg_send and these ops (cf_teleport_op):
 *   set_state{state, display?, display_timer_reset?}   [gTeleportDisplay = display;] gAgent.setTeleportState(state);
 *                                                      [gTeleportDisplayTimer.reset();]
 *   display{value?, timer_reset?}                      gTeleportDisplay = value (default true) [+ timer reset]
 *   ui_sound{name}                                     make_ui_sound(name)
 *   progress_cancel{visible, label?}                   gViewerWindow->setProgressCancelButtonVisible (label default
 *                                                      LLTrans "Cancel")
 *   progress_message{text | key}                       gAgent.setTeleportMessage(text, or sTeleportProgressMessages[key])
 *   started_signal                                     LLViewerMessage::mTeleportStartedSignal()
 *   hud_spiral                                         the LLHUDEffectSpiral at the agent + sendEffects()
 *   set_home{handle, pos}                              gAgent.setHomePosRegion
 *   post_teleport_notifiers                            new LLPostTeleportNotifiers()
 *   stop_tracking                                      LLTracker::stopTracking + LLWorldMap::cancelTracking
 *   set_flying{value}  stop_typing  stand_up           gAgent.setFlying / stopTyping / standUp
 *   get_off_object                                     teleportCore's "force stand up" (avatar sitting on a parent)
 *   parcel_teleport_failed                             LLViewerParcelMgr::onTeleportFailed()
 *   parcel_teleport_finished{local, pos_global | pos_agent}  LLViewerParcelMgr::onTeleportFinished
 *   local_arrive{pos, look_at, reset_view}             process_teleport_local's setPositionAgent, slamLookAt,
 *                                                      [resetView(true, true)], updateCamera, send_agent_update
 *   handoff{sim_ip, sim_port, handle, size_x?, size_y?, seed_cap, flags?, stop_tracking?, stand_up?, moving?,
 *           moving_message?}                           process_teleport_finish's handoff in Firestorm's order:
 *                                                      enableCircuit, addRegion, [beacon off], [standUp],
 *                                                      UseCircuitCode, send_complete_agent_movement,
 *                                                      [setTeleportState(MOVING), setTeleportMessage(moving_message
 *                                                      or "contacting")], setSeedCapability
 *   set_setting{name, value, group?: "global"|"account"}  typed by the control
 *   voice_hidden{value}                                LLVoiceClient::setHidden
 *   derender_reset                                     gObjectList.resetDerenderList()
 *   draw_distance_step                                 teleportCore's FSRenderFarClipStepping block
 *   reset_view{reset_camera?=true, change_camera?=false}  gAgentCamera.resetView
 *   env_shared                                         LLEnvironment::setSharedEnvironment()
 *   nearby_chat_separator{add?=true}                   [LLAgent::addTPNearbyChatSeparator()]; the flag cleared
 *   reset_early_appearance                             LLVOAvatar::resetEarlyAppearanceList()
 *   caps_after_teleport                                handleTeleportFinished's onCapabilitiesReceivedAfterTeleport
 *                                                      wiring (now, or when the region's caps arrive)
 *   log{level, text}                                   the log, tag "Teleport"
 *   mute{id, name, type?}                              LLMuteList::add (the Block button)
 *   im_simple{to, message, dialog, id?}                send_simple_im
 *   im_reply{to, message, dialog, id?, from_name?, offline?, bucket?}   pack_instant_message + sendReliableMessage
 *   hide_floater{name}  show_floater{name, key?}       LLFloaterReg
 *   deselect_land  media_clear_focus                   teleportCore's LLViewerParcelMgr::deselectLand /
 *                                                      LLViewerMediaFocus::clearFocus
 *   not_using_destination_guide                        LLFirstUse::notUsingDestinationGuide(false)
 *   set_keeps_look_at{value}                           LLAgent::mbTeleportKeepsLookAt
 *   focus_off_avatar                                   doTeleportViaLocationLookAt's camera detach
 *   rlv_set_can_cancel_tp{value}                       gRlvHandler.setCanCancelTp
 *   rlv_busy_message{to, text}                         RlvUtil::sendBusyMessage
 *   send_do_not_disturb{to, session_id?}               send_do_not_disturb_message
 *   send_rejecting_tp_offers{to}                       send_rejecting_tp_offers_message
 *   send_lures{ids, message}                           send_lures (teleport_request_callback's Yes)
 *   flash_window{seconds?=5}                           LLWindow::flashIcon
 *   slurl_from_pos_global{pos_global, request_id}      LLLandmarkActions::getSLURLfromPosGlobal -> slurl_result
 *   ui_usage{command}                                  LLUIUsage::logCommand
 *   bridge_teleport{pos_global}                        LLAgent::teleportBridgeGlobal (the LSL bridge)
 *   music_state{playing}                               the C# parcel stream is AUDIO_PLAYING (LLStatusBar's stream button)
 *   report_nearby_chat{text | key, args?}              FSCommon::report_to_nearby_chat(text or LLTrans::getString)
 *   script_channel{channel, text}                      FSCommon::send_message_to_script_channel
 *   set_setting group "warning"                        gWarningSettings (FirstMediaFilter)
 * Parcel music requests (native -> C#): parcel_music{has_parcel, agent_parcel_update, music_url, local_id, has_region,
 *   region_id} (processParcelProperties' music block), stream_toggle{enable} (LLStatusBar::toggleStream),
 *   audio_teleport_started / audio_teleport_finished{local} / audio_teleport_failed (LLViewerAudio's hooks).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>
#include <string>

namespace cf
{
    namespace teleport_bridge
    {
        // ---- library thread ----
        void init();                // registers the op handler with the message API
        void tick();                // republishes the snapshot when it changed
        // A native teleport request or event for the C# (the JSON object above). Republishes the snapshot first, so
        // the C# reads the state the request was made in (publish_snapshot false: logout / shutdown, when the state
        // the snapshot reads may be going away).
        void request(const std::string& json, bool publish_snapshot = true);

        // The C#'s published request status (LLAgent's status queries read these; never wait)
        bool hasPendingRequest();           // hasPendingTeleportRequest()
        bool requestFailed();               // mTeleportRequest && status == kFailed (getTeleportState's override)
        bool hasRestartableFailedRequest(); // hasRestartableFailedTeleportRequest()
        bool canRestoreCanceled();          // canRestoreCanceledTeleport()
        // Parcel music (C#, unity/Runtime/Audio), for LLStatusBar: LLViewerMedia::hasParcelAudio / isParcelAudioPlaying
        bool hasParcelAudio();
        bool isParcelAudioPlaying();

        // ---- any thread (the C API) ----
        void    op(const char* json);
        int32_t pollRequest(char* buffer, int32_t capacity);
        void    publishStatus(const char* json);
        int32_t readSnapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial);
    }
}
