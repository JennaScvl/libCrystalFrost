// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;

namespace CrystalFrost.Runtime.Teleport
{
    public sealed class TeleportMessages
    {
        public static readonly string[] Subscribed =
        {
            "TeleportStart", "TeleportProgress", "TeleportFinish", "TeleportFailed", "TeleportLocal",
        };

        private readonly AgentSnapshot gSnapshot;
        private readonly LLAgentTeleport gAgent;

        public TeleportMessages(AgentSnapshot snapshot, LLAgentTeleport agent)
        {
            gSnapshot = snapshot;
            gAgent = agent;
        }

        public bool Dispatch(JsonValue msg)
        {
            switch (msg["name"].AsString())
            {
                case "TeleportStart": ProcessTeleportStart(msg); return true;
                case "TeleportProgress": ProcessTeleportProgress(msg); return true;
                case "TeleportFinish": ProcessTeleportFinish(msg); return true;
                case "TeleportFailed": ProcessTeleportFailed(msg); return true;
                case "TeleportLocal": ProcessTeleportLocal(msg); return true;
                default: return false;
            }
        }

        private static JsonValue Field(JsonValue msg, string block, string field) => msg["blocks"][block][0][field];
        private static bool HasBlock(JsonValue msg, string block) => msg["blocks"][block].Count > 0;

        private void UpdateProgressCancel(uint teleport_flags)
        {
            if (((teleport_flags & TeleportFlags.DISABLE_CANCEL) != 0 && !gSnapshot.SettingBool("FSAlwaysShowTPCancel")) ||
                !RlvTeleport.GetCanCancelTp())
            {
                TeleportService.Op("progress_cancel", JsonValue.Object().Set("visible", false));
            }
            else
            {
                TeleportService.Op("progress_cancel", JsonValue.Object().Set("visible", true)
                    .Set("label", TeleportStrings.Trans("Cancel")));
            }
        }

        // then this info is news to us.
        public void ProcessTeleportStart(JsonValue msg)
        {
            // on teleport, don't tell them about destination guide anymore
            uint teleport_flags = Field(msg, "Info", "TeleportFlags").AsUInt();

            if (gAgent.GetTeleportState() == ETeleportState.TELEPORT_MOVING)
            {
                // Race condition?
                TeleportService.Log("WARNING", "Got TeleportStart, but teleport already in progress. TeleportFlags=" + teleport_flags);
            }

            TeleportService.Log("DEBUG", "Got TeleportStart with TeleportFlags=" + teleport_flags +
                                         ". gAgent.mTeleportState: " + (int)gAgent.GetTeleportState());

            // *NOTE: The server sends two StartTeleport packets when you are teleporting to a LM
            TeleportService.Op("started_signal");

            UpdateProgressCancel(teleport_flags);

            // Freeze the UI and show progress bar
            // Note: could add data here to differentiate between normal teleport and death.

            if (gAgent.GetTeleportState() == ETeleportState.TELEPORT_NONE)
            {
                gAgent.SetTeleportState(ETeleportState.TELEPORT_START, display: true);
                TeleportService.Op("ui_sound", JsonValue.Object().Set("name", "UISndTeleportOut"));

                TeleportService.Log("INFO", "Teleport initiated by remote TeleportStart message with TeleportFlags: " + teleport_flags);

                // Don't call LLFirstUse::useTeleport here because this could be
                // due to being killed, which would send you home, not to a Telehub
            }
        }

        public void ProcessTeleportProgress(JsonValue msg)
        {
            LLUUID agent_id = Field(msg, "AgentData", "AgentID").AsUUID();
            if (gSnapshot.AgentId != agent_id || gAgent.GetTeleportState() == ETeleportState.TELEPORT_NONE)
            {
                TeleportService.Log("WARNING", "Unexpected teleport progress message.");
                return;
            }
            uint teleport_flags = Field(msg, "Info", "TeleportFlags").AsUInt();
            UpdateProgressCancel(teleport_flags);

            string buffer = Field(msg, "Info", "Message").AsString();
            TeleportService.Log("DEBUG", "teleport progress: " + buffer + " flags: " + teleport_flags);

            //Sorta hacky...default to using simulator raw messages
            //if we don't find the coresponding mapping in our progress mappings
            string message = buffer;

            if (TeleportStrings.TeleportProgressMessages.TryGetValue(buffer, out string mapped))
            {
                message = mapped;
            }

            TeleportService.Op("progress_message", JsonValue.Object().Set("text", TeleportStrings.Progress(message)));
        }

        // We're going to pretend to be a new agent
        public void ProcessTeleportFinish(JsonValue msg)
        {
            TeleportService.Log("DEBUG", "Received TeleportFinish message");
            LLUUID agent_id = Field(msg, "Info", "AgentID").AsUUID();
            if (agent_id != gSnapshot.AgentId)
            {
                TeleportService.Log("WARNING", "Got teleport notification for wrong agent " + agent_id + " expected " +
                                               gSnapshot.AgentId + ", ignoring!");
                return;
            }

            if (gAgent.GetTeleportState() == ETeleportState.TELEPORT_NONE)
            {
                if (gAgent.CanRestoreCanceledTeleport())
                {
                    // Server either ignored teleport cancel message or did not receive it in time.
                    // This message can't be ignored since teleport is complete at server side
                    TeleportService.Log("INFO", "Restoring canceled teleport request");
                    gAgent.RestoreCanceledTeleportRequest();
                }
                else
                {
                    // Race condition? Make sure all variables are set correctly for teleport to work
                    TeleportService.Log("WARNING", "Teleport 'finish' message without 'start'. Setting state to TELEPORT_REQUESTED");
                    TeleportService.Op("display", JsonValue.Object().Set("display", true).Set("timer_reset", false));
                    TeleportService.Op("started_signal");
                    gAgent.SetTeleportState(ETeleportState.TELEPORT_REQUESTED);
                    TeleportService.Op("ui_sound", JsonValue.Object().Set("name", "UISndTeleportOut"));
                }
            }
            else if (gAgent.GetTeleportState() == ETeleportState.TELEPORT_MOVING)
            {
                TeleportService.Log("WARNING", "Teleport message in the middle of other teleport");
            }

            // Teleport is finished; it can't be cancelled now.
            TeleportService.Op("progress_cancel", JsonValue.Object().Set("visible", false));

            // Do teleport effect for where you're leaving
            // VEFFECT: TeleportStart
            TeleportService.Op("hud_spiral", JsonValue.Object().Set("at", "agent"));

            uint location_id = Field(msg, "Info", "LocationID").AsUInt();
            string sim_ip = Field(msg, "Info", "SimIP").AsString();
            uint sim_port = Field(msg, "Info", "SimPort").AsUInt();
            //msg->getVector3Fast(_PREHASH_Info, _PREHASH_Position, pos);
            //msg->getVector3Fast(_PREHASH_Info, _PREHASH_LookAt, look_at);
            ulong region_handle = Field(msg, "Info", "RegionHandle").AsULong();
            uint teleport_flags = Field(msg, "Info", "TeleportFlags").AsUInt();
            LLVector3 pos = LLVector3.zero;

            // <FS:CR> Aurora Sim
            uint region_size_x = 256;
            uint region_size_y = 256;
            // </FS:CR> Aurora Sim

            string seedCap = Field(msg, "Info", "SeedCapability").AsString();

            TeleportService.Log("DEBUG", "TeleportFinish message params are: sim_ip " + sim_ip + " sim_port " + sim_port +
                                         " region_handle " + region_handle + " teleport_flags " + teleport_flags +
                                         " seedCap " + seedCap + " location_id " + location_id);

            // update home location if we are teleporting out of prelude - specific to teleporting to welcome area
            if ((teleport_flags & TeleportFlags.SET_HOME_TO_TARGET) != 0 && !gSnapshot.IsGodlike)
            {
                TeleportService.Op("set_home", JsonValue.Object()
                    .Set("handle", region_handle.ToString(System.Globalization.CultureInfo.InvariantCulture))
                    .Set("pos", JsonValue.Vec(pos)));

                TeleportService.Op("post_teleport_notifiers");
            }

            TeleportService.Log("INFO", "process_teleport_finish() handing off to sim_host " + sim_ip + ":" + sim_port);
            TeleportService.Op("handoff", JsonValue.Object()
                .Set("sim_ip", sim_ip)
                .Set("sim_port", sim_port)
                .Set("handle", region_handle.ToString(System.Globalization.CultureInfo.InvariantCulture))
                .Set("size_x", region_size_x)
                .Set("size_y", region_size_y)
                .Set("seed_cap", seedCap)
                .Set("stop_tracking", gSnapshot.SettingBool("FSDisableBeaconAfterTeleport"))
                .Set("stand_up", true)
                .Set("flags", teleport_flags));

            TeleportService.Log("INFO", "Calling send_complete_agent_movement() and setting state to TELEPORT_MOVING");
            gAgent.SetTeleportState(ETeleportState.TELEPORT_MOVING);
            TeleportService.Op("progress_message", JsonValue.Object().Set("text", TeleportStrings.Progress("contacting")));

            // <FS:TJ> Fixes OpenSim race condition on grid change not having updated Grid Info yet
            // </FS:TJ>

            // Don't send camera updates to the new region until we're
            // actually there...

            // <FS:Ansariel> Copied from process_teleport_local: Keep us flying if we
            //               were flying before the teleport or we always want to fly
            //               after a TP.
            if ((teleport_flags & TeleportFlags.IS_FLYING) != 0 || gSnapshot.SettingBool("FSFlyAfterTeleport"))
            {
                TeleportService.Op("set_flying", JsonValue.Object().Set("value", true));
            }
            else
            {
                TeleportService.Op("set_flying", JsonValue.Object().Set("value", false));
            }
            // </FS:Ansariel>

            // <FS:Ansariel> Stop typing after teleport (possible fix for FIRE-7273)
            TeleportService.Op("stop_typing");

            // Now do teleport effect for where you're going.
            // VEFFECT: TeleportEnd
            TeleportService.Op("hud_spiral", JsonValue.Object().Set("at", "agent"));

            //  gTeleportDisplay = true;
            //  gTeleportDisplayTimer.reset();
            //  gViewerWindow->setShowProgress(true);
        }

        private void HandlePromptForMaturityLevelChangeCallback(JsonValue payload, NotificationResponse response)
        {
            if (response.Option == 0)
            {
                // set the preference to the maturity of the region we're calling
                int preferredMaturity = payload["_region_access"].AsInt() & 0xFF;
                TeleportService.Op("set_setting", JsonValue.Object()
                    .Set("name", "PreferredMaturity").Set("value", preferredMaturity).Set("type", "U32"));
            }
        }

        private void HandlePromptForMaturityLevelChangeAndReteleportCallback(JsonValue payload, NotificationResponse response)
        {
            if (response.Option == 0)
            {
                // set the preference to the maturity of the region we're calling
                int preferredMaturity = payload["_region_access"].AsInt() & 0xFF;
                TeleportService.Op("set_setting", JsonValue.Object()
                    .Set("name", "PreferredMaturity").Set("value", preferredMaturity).Set("type", "U32"));
                gAgent.SetMaturityRatingChangeDuringTeleport(preferredMaturity);
                gAgent.RestartFailedTeleportRequest();
            }
            else
            {
                gAgent.ClearTeleportRequest();
            }
            TeleportService.PublishStatus();
        }

        public bool HandleTeleportAccessBlocked(JsonValue llsdBlock, string notificationID, string defaultMessage)
        {
            bool returnValue = false;
            if (llsdBlock.Has("_region_access"))
            {
                int regionAccess = llsdBlock["_region_access"].AsInt() & 0xFF;
                string regionMaturity = TeleportStrings.AccessToString(regionAccess);
                llsdBlock.Set("REGIONMATURITY_CAP", regionMaturity);
                regionMaturity = regionMaturity.ToLowerInvariant();
                llsdBlock.Set("REGIONMATURITY", regionMaturity);

                string tp_failure_notification = null;
                bool skip_notif = false;
                string notifySuffix = "";

                if (notificationID == "TeleportEntryAccessBlocked")
                {
                    notifySuffix = "_Notify";
                    if (regionAccess == SimAccess.MATURE)
                    {
                        if (gSnapshot.IsTeen)
                        {
                            gAgent.ClearTeleportRequest();
                            tp_failure_notification = ClientNotifications.Add(notificationID + "_AdultsOnlyContent", llsdBlock);
                            returnValue = true;

                            notifySuffix = "_NotifyAdultsOnly";
                        }
                        else if (gSnapshot.PrefersPG)
                        {
                            if (gAgent.HasRestartableFailedTeleportRequest())
                            {
                                tp_failure_notification = ClientNotifications.Add(notificationID + "_ChangeAndReTeleport", llsdBlock,
                                    llsdBlock.Clone(), HandlePromptForMaturityLevelChangeAndReteleportCallback);
                                returnValue = true;
                            }
                            else
                            {
                                gAgent.ClearTeleportRequest();
                                tp_failure_notification = ClientNotifications.Add(notificationID + "_Change", llsdBlock,
                                    llsdBlock.Clone(), HandlePromptForMaturityLevelChangeCallback);
                                returnValue = true;
                            }
                        }
                        else
                        {
                            gAgent.ClearTeleportRequest();
                            tp_failure_notification = ClientNotifications.Add(notificationID + "_PreferencesOutOfSync", llsdBlock,
                                llsdBlock.Clone(), HandlePromptForMaturityLevelChangeCallback);
                            returnValue = true;
                        }
                    }
                    else if (regionAccess == SimAccess.ADULT)
                    {
                        if (!gSnapshot.IsAdult)
                        {
                            gAgent.ClearTeleportRequest();
                            tp_failure_notification = ClientNotifications.Add(notificationID + "_AdultsOnlyContent", llsdBlock);
                            returnValue = true;

                            notifySuffix = "_NotifyAdultsOnly";
                        }
                        else if (gSnapshot.PrefersPG || gSnapshot.PrefersMature)
                        {
                            if (gAgent.HasRestartableFailedTeleportRequest())
                            {
                                tp_failure_notification = ClientNotifications.Add(notificationID + "_ChangeAndReTeleport", llsdBlock,
                                    llsdBlock.Clone(), HandlePromptForMaturityLevelChangeAndReteleportCallback);
                                returnValue = true;
                            }
                            else
                            {
                                gAgent.ClearTeleportRequest();
                                tp_failure_notification = ClientNotifications.Add(notificationID + "_Change", llsdBlock,
                                    llsdBlock.Clone(), HandlePromptForMaturityLevelChangeCallback);
                                returnValue = true;
                            }
                        }
                        else
                        {
                            gAgent.ClearTeleportRequest();
                            tp_failure_notification = ClientNotifications.Add(notificationID + "_PreferencesOutOfSync", llsdBlock,
                                llsdBlock.Clone(), HandlePromptForMaturityLevelChangeCallback);
                            returnValue = true;
                        }
                    }
                } // End of special handling for "TeleportEntryAccessBlocked"
                else
                {
                    if (notificationID == "RegionTPAccessBlocked")
                    {
                        bool can_change_maturity = regionAccess == SimAccess.MATURE ? gSnapshot.IsMature : gSnapshot.IsAdult;
                        if (can_change_maturity)
                        {
                            TeleportService.Op("show_floater", JsonValue.Object()
                                .Set("name", "maturity_dialog").Set("key", regionAccess));
                            skip_notif = true;
                        }
                        else
                        {
                            gAgent.ClearTeleportRequest();
                            tp_failure_notification = ClientNotifications.Add("RegionTPAccessBlocked_NotifyAdultsOnly", llsdBlock);
                        }
                    }
                    else
                    {
                        // Normal case, no message munging
                        gAgent.ClearTeleportRequest();
                        if (TeleportStrings.TemplateExists(notificationID))
                        {
                            tp_failure_notification = ClientNotifications.Add(notificationID, llsdBlock, llsdBlock.Clone());
                        }
                        else
                        {
                            llsdBlock.Set("MESSAGE", defaultMessage);
                            tp_failure_notification = ClientNotifications.Add("GenericAlertOK", llsdBlock);
                        }
                    }
                    returnValue = true;
                }

                if (tp_failure_notification == null && !skip_notif)
                {
                    // Given a simple notification if no tp_failure_notification is set or it is ignore
                    ClientNotifications.Add(notificationID + notifySuffix, llsdBlock);
                }
            }

            return returnValue;
        }

        public void ProcessTeleportFailed(JsonValue msg)
        {
            TeleportService.Log("WARNING", "Received TeleportFailed message");

            string message_id;     // Tag from server, like "RegionEntryAccessBlocked"
            string big_reason;     // Actual message to display
            JsonValue args = JsonValue.Object();

            TeleportService.Op("parcel_teleport_failed");

            // if we have additional alert data
            if (HasBlock(msg, "AlertInfo") && Field(msg, "AlertInfo", "Message").AsBytes().Length > 0)
            {
                // Get the message ID
                message_id = Field(msg, "AlertInfo", "Message").AsString();
                big_reason = TeleportStrings.Error(message_id);
                if (big_reason.Length <= 0)
                {
                    // Nothing found in the map - use what the server returned in the original message block
                    big_reason = Field(msg, "Info", "Reason").AsString();
                }
                TeleportService.Log("WARNING", "AlertInfo message_id " + message_id + " reason: " + big_reason);

                string llsd_raw = Field(msg, "AlertInfo", "ExtraParams").AsString();
                if (llsd_raw.Length > 0)
                {
                    JsonValue llsd_block = LLSDText.Deserialize(llsd_raw);
                    if (llsd_block == null)
                    {
                        TeleportService.Log("WARNING", "process_teleport_failed: Attempted to read alert parameter data into LLSD but failed:" + llsd_raw);
                    }
                    else
                    {
                        if (!llsd_block.IsObject) llsd_block = JsonValue.Object();
                        TeleportService.Log("WARNING", "AlertInfo llsd block received: " + llsd_block);
                        if (llsd_block.Has("REGION_NAME"))
                        {
                            string region_name = llsd_block["REGION_NAME"].AsString();
                            if (region_name.Length != 0)
                            {
                                big_reason = TeleportStrings.Format(big_reason, JsonValue.Object().Set("REGION_NAME", region_name));
                            }
                        }
                        if (HandleTeleportAccessBlocked(llsd_block, message_id, args["REASON"].AsString()))
                        {
                            if (gAgent.GetTeleportState() != ETeleportState.TELEPORT_NONE)
                            {
                                TeleportService.Log("WARNING", "called handle_teleport_access_blocked, setting state to TELEPORT_NONE");
                                gAgent.SetTeleportState(ETeleportState.TELEPORT_NONE);
                            }
                            return;
                        }
                    }
                }
                args.Set("REASON", big_reason);
            }
            else
            {
                // Extra message payload not found - use what the simulator sent
                message_id = Field(msg, "Info", "Reason").AsString();

                big_reason = TeleportStrings.Error(message_id);
                if (big_reason.Length > 0)
                {
                    // Substitute verbose reason from the local map
                    args.Set("REASON", big_reason);
                }
                else
                {
                    // Nothing found in the map - use what the server returned
                    args.Set("REASON", message_id);
                }
            }
            TeleportService.Log("WARNING", "Displaying CouldNotTeleportReason string, REASON= " + args["REASON"].AsString());

            // <FS:Ansariel> Stop typing after teleport (possible fix for FIRE-7273)
            TeleportService.Op("stop_typing");

            TeleportService.Log("INFO", "Teleport error, message_id=" + message_id);
            if (!gSnapshot.BridgeCanUse || message_id != "Could not teleport closer to destination")
            {
                ClientNotifications.Add("CouldNotTeleportReason", args);
            }

            if (gAgent.GetTeleportState() != ETeleportState.TELEPORT_NONE)
            {
                TeleportService.Log("WARNING", "End of process_teleport_failed(). Reason message arg is " + args["REASON"].AsString() +
                                               ". Setting state to TELEPORT_NONE");
                gAgent.SetTeleportState(ETeleportState.TELEPORT_NONE);
            }

            // <FS:TJ> Fixes OpenSim race condition on grid change not having updated Grid Info yet
            // </FS:TJ>
        }

        public void ProcessTeleportLocal(JsonValue msg)
        {
            TeleportService.Log("INFO", "Received TeleportLocal message");

            LLUUID agent_id = Field(msg, "Info", "AgentID").AsUUID();
            if (agent_id != gSnapshot.AgentId)
            {
                TeleportService.Log("WARNING", "Got teleport notification for wrong agent " + agent_id + " expected " +
                                               gSnapshot.AgentId + ", ignoring!");
                return;
            }

            uint location_id = Field(msg, "Info", "LocationID").AsUInt();
            LLVector3 pos = Field(msg, "Info", "Position").AsVec3();
            LLVector3 look_at = Field(msg, "Info", "LookAt").AsVec3();
            uint teleport_flags = Field(msg, "Info", "TeleportFlags").AsUInt();

            TeleportService.Log("INFO", "Message params are location_id " + location_id + " teleport_flags " + teleport_flags);
            if (gAgent.GetTeleportState() != ETeleportState.TELEPORT_NONE)
            {
                if (gAgent.GetTeleportState() == ETeleportState.TELEPORT_LOCAL)
                {
                    // To prevent TeleportStart messages re-activating the progress screen right
                    // after tp, keep the teleport state and let progress screen clear it after a short delay
                    // (progress screen is active but not visible)  *TODO: remove when SVC-5290 is fixed
                    LLAgentTeleport.TeleportDisplay(true, true);
                }
                else
                {
                    TeleportService.Log("WARNING", "State is not TELEPORT_LOCAL: " +
                                                   LLAgentTeleport.TeleportStateName(gAgent.GetTeleportState()) +
                                                   ", setting state to TELEPORT_NONE");
                    gAgent.SetTeleportState(ETeleportState.TELEPORT_NONE);
                }
            }

            // Sim tells us whether the new position is off the ground
            // <FS:Ansariel> Always fly after TP option
            if ((teleport_flags & TeleportFlags.IS_FLYING) != 0 || gSnapshot.SettingBool("FSFlyAfterTeleport"))
            {
                TeleportService.Op("set_flying", JsonValue.Object().Set("value", true));
            }
            else
            {
                TeleportService.Op("set_flying", JsonValue.Object().Set("value", false));
            }

            // <FS:Ansariel> Stop typing after teleport (possible fix for FIRE-7273)
            TeleportService.Op("stop_typing");

            bool reset_view = gSnapshot.SettingBool("FSResetCameraOnTP");
            TeleportService.Op("local_arrive", JsonValue.Object()
                .Set("pos", JsonValue.Vec(pos))
                .Set("look_at", JsonValue.Vec(look_at))
                .Set("reset_view", reset_view)
                .Set("keeps_look_at_check", gSnapshot.TeleportKeepsLookAt));

            // Let the interested parties know we've teleported.
            // Vadim *HACK: Agent position seems to get reset (to render position?)
            //              on each frame, so we have to pass the new position manually.
            LLVector3d origin = gSnapshot.RegionOriginGlobal;
            TeleportService.Op("parcel_teleport_finished", JsonValue.Object()
                .Set("local", true)
                .Set("pos_global", JsonValue.Vec(origin.X + pos.X, origin.Y + pos.Y, origin.Z + pos.Z)));
        }
    }
}
