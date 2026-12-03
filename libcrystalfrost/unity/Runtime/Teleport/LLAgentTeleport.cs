// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Generic;
using System.Globalization;

namespace CrystalFrost.Runtime.Teleport
{
    public static class TeleportFlags
    {
        public const uint SET_HOME_TO_TARGET = 1u << 0;
        public const uint SET_LAST_TO_TARGET = 1u << 1;
        public const uint VIA_LURE = 1u << 2;
        public const uint VIA_LANDMARK = 1u << 3;
        public const uint VIA_LOCATION = 1u << 4;
        public const uint VIA_HOME = 1u << 5;
        public const uint VIA_TELEHUB = 1u << 6;
        public const uint VIA_LOGIN = 1u << 7;
        public const uint VIA_GODLIKE_LURE = 1u << 8;
        public const uint GODLIKE = 1u << 9;
        public const uint DISABLE_CANCEL = 1u << 11;
        public const uint VIA_REGION_ID = 1u << 12;
        public const uint IS_FLYING = 1u << 13;
    }

    public abstract class LLTeleportRequest
    {
        public enum EStatus { kPending, kStarted, kFailed, kRestartPending }

        private static readonly Dictionary<EStatus, string> sTeleportStatusName = new Dictionary<EStatus, string>
        {
            { EStatus.kPending, "kPending" }, { EStatus.kStarted, "kStarted" },
            { EStatus.kFailed, "kFailed" }, { EStatus.kRestartPending, "kRestartPending" },
        };

        protected LLTeleportRequest() { Status = EStatus.kPending; }

        public EStatus Status { get; set; }

        public abstract string Kind { get; }

        public static string StatusName(EStatus status) =>
            sTeleportStatusName.TryGetValue(status, out string s) ? s : "INVALID";

        public virtual string Describe() => "status " + StatusName(Status) + "(" + (int)Status + ")";

        public virtual bool CanRestartTeleport() => false;

        internal virtual bool CanRestartQuiet => false;

        public abstract void StartTeleport(LLAgentTeleport agent);

        public virtual void RestartTeleport(LLAgentTeleport agent) { }
    }

    public class LLTeleportRequestViaLandmark : LLTeleportRequest
    {
        public LLUUID LandmarkId { get; }
        public LLVector3d? LandmarkPosGlobal { get; }

        public LLTeleportRequestViaLandmark(LLUUID landmarkId, LLVector3d? posGlobal, bool log = true)
        {
            LandmarkId = landmarkId;
            LandmarkPosGlobal = posGlobal;
            if (log)
            {
                // Workaround to not log twice for LLTeleportRequestViaLure, besides this wouldn't have logged fully.
                TeleportService.Log("INFO", "LLTeleportRequestViaLandmark created, " + Describe());
            }
        }

        public override string Kind => "landmark";
        internal override bool CanRestartQuiet => true;

        public override string Describe() => "landmark " + LandmarkId + " " + base.Describe();

        public override bool CanRestartTeleport()
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLandmark::canRestartTeleport? -> true, " + Describe());
            return true;
        }

        public override void StartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLandmark::startTeleport, " + Describe());
            agent.DoTeleportViaLandmark(LandmarkId, LandmarkPosGlobal);
        }

        public override void RestartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLandmark::restartTeleport, " + Describe());
            agent.DoTeleportViaLandmark(LandmarkId, LandmarkPosGlobal);
        }
    }

    public sealed class LLTeleportRequestViaLure : LLTeleportRequestViaLandmark
    {
        public bool IsLureGodLike { get; }

        public LLTeleportRequestViaLure(LLUUID lureId, bool isLureGodLike) : base(lureId, null, false)
        {
            IsLureGodLike = isLureGodLike;
            TeleportService.Log("INFO", "LLTeleportRequestViaLure created: " + Describe());
        }

        public override string Kind => "lure";
        internal override bool CanRestartQuiet => false;

        public override string Describe() => "mIsLureGodLike " + (IsLureGodLike ? 1 : 0) + " " + base.Describe();

        public override bool CanRestartTeleport()
        {
            // stinson 05/17/2012 : cannot restart a teleport via lure because of server-side restrictions
            TeleportService.Log("INFO", "LLTeleportRequestViaLure::canRestartTeleport? -> false");
            return false;
        }

        public override void StartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLure::startTeleport");
            agent.DoTeleportViaLure(LandmarkId, IsLureGodLike);
        }
    }

    public class LLTeleportRequestViaLocation : LLTeleportRequest
    {
        public LLVector3d PosGlobal { get; }

        public LLTeleportRequestViaLocation(LLVector3d posGlobal) { PosGlobal = posGlobal; }

        public override string Kind => "location";
        internal override bool CanRestartQuiet => true;

        public override string Describe() => "mPosGlobal " + Fmt(PosGlobal) + " " + base.Describe();

        public override bool CanRestartTeleport()
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLocation::canRestartTeleport -> true");
            return true;
        }

        public override void StartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLocation::startTeleport");
            agent.DoTeleportViaLocation(PosGlobal);
        }

        public override void RestartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLocation::restartTeleport");
            agent.DoTeleportViaLocation(PosGlobal);
        }

        internal static string Fmt(LLVector3d v) =>
            string.Format(CultureInfo.InvariantCulture, "{{ {0}, {1}, {2} }}", v.X, v.Y, v.Z);
    }

    public sealed class LLTeleportRequestViaLocationLookAt : LLTeleportRequestViaLocation
    {
        public LLVector3 LookAt { get; }

        public LLTeleportRequestViaLocationLookAt(LLVector3d posGlobal, LLVector3 lookAt) : base(posGlobal)
        {
            LookAt = lookAt;
            TeleportService.Log("INFO", "LLTeleportRequestViaLocationLookAt created");
        }

        public override string Kind => "location_look_at";

        public override bool CanRestartTeleport()
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLocationLookAt::canRestartTeleport -> true");
            return true;
        }

        public override void StartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLocationLookAt::startTeleport");
            agent.DoTeleportViaLocationLookAt(PosGlobal, LookAt);
        }

        public override void RestartTeleport(LLAgentTeleport agent)
        {
            TeleportService.Log("INFO", "LLTeleportRequestViaLocationLookAt::restartTeleport");
            agent.DoTeleportViaLocationLookAt(PosGlobal, LookAt);
        }
    }

    public sealed class LLAgentTeleport
    {
        private readonly AgentSnapshot mSnapshot;

        private LLTeleportRequest mTeleportRequest;
        private LLTeleportRequest mTeleportCanceled;
        private bool mIsMaturityRatingChangingDuringTeleport;
        private int mMaturityRatingChange;
        private bool mTPNeedsNeabyChatSeparator;

        private ETeleportState mTeleportState;
        private long mLastStateOpAt = long.MinValue;
        private long mLastStateOpSerial;

        public LLAgentTeleport(AgentSnapshot snapshot) { mSnapshot = snapshot; }

        public LLTeleportRequest Request => mTeleportRequest;


        internal void SyncStateFromSnapshot()
        {
            long done = mSnapshot.TeleportOpsDone;
            bool current = done >= 0
                ? done >= mLastStateOpSerial
                : TpClock.Ms - mLastStateOpAt > 500 && mSnapshot.ReceivedAtMs > mLastStateOpAt;
            if (current) mTeleportState = mSnapshot.TeleportState;
        }

        public ETeleportState GetTeleportState()
        {
            return (mTeleportRequest != null && mTeleportRequest.Status == LLTeleportRequest.EStatus.kFailed)
                ? ETeleportState.TELEPORT_NONE
                : mTeleportState;
        }

        public static string TeleportStateName(ETeleportState state) =>
            Enum.IsDefined(typeof(ETeleportState), state) ? state.ToString() : "INVALID";

        public void SetTeleportState(ETeleportState state, bool display = false, bool displayTimerReset = false)
        {
            if (mTeleportRequest != null && state != ETeleportState.TELEPORT_NONE &&
                mTeleportRequest.Status == LLTeleportRequest.EStatus.kFailed)
            {
                // A late message has come in regarding a failed teleport.
                // We have already decided that it failed so should not reinitiate the teleport sequence in the viewer.
                TeleportService.Log("WARNING", "Attempt to set teleport state to " + (int)state +
                                               " for previously failed teleport.  Ignore!");
                if (display || displayTimerReset) TeleportDisplay(display, displayTimerReset);
                return;
            }
            TeleportService.Log("DEBUG", "Setting teleport state to " + TeleportStateName(state) + "(" + (int)state + ")" +
                                         " Previous state: " + TeleportStateName(mTeleportState) + "(" + (int)mTeleportState + ")");
            mTeleportState = state;
            mLastStateOpAt = TpClock.Ms;
            JsonValue args = JsonValue.Object().Set("state", (int)state);
            if (display) args.Set("display", true);
            if (displayTimerReset) args.Set("display_timer_reset", true);
            mLastStateOpSerial = TeleportService.Op("set_state", args);
        }

        public static void TeleportDisplay(bool display, bool timerReset) =>
            TeleportService.Op("display", display
                ? JsonValue.Object().Set("display", true).Set("timer_reset", timerReset)
                : JsonValue.Object().Set("value", true).Set("timer_reset", timerReset).Set("keep", true));


        public bool TeleportCore(bool is_local = false)
        {
            TeleportService.Log("DEBUG", "In teleport core");
            if (mTeleportState != ETeleportState.TELEPORT_NONE && mTeleportState != ETeleportState.TELEPORT_PENDING)
            {
                TeleportService.Log("WARNING", "Attempt to teleport when already teleporting.");
                //return false; //LO - yea, lets not return here, we may be stuck in TP and if we are, letting this go through will get us out;
            }

            // force stand up and stop a sitting animation (if any), see MAINT-3969
            if (mSnapshot.Sitting)
            {
                TeleportService.Op("get_off_object");
            }

            // Don't call LLFirstUse::useTeleport because we don't know
            // yet if the teleport will succeed.  Look in
            // process_teleport_location_reply

            TeleportService.Op("core_ui", JsonValue.Object()
                .Set("hide_world_map", !mSnapshot.SettingBool("FSDoNotHideMapOnTeleport")));

            // Close all pie menus, deselect land, etc.
            // Don't change the camera until we know teleport succeeded. JC
            TeleportService.Op("reset_view", JsonValue.Object().Set("reset", false).Set("change_camera", false));

            // local logic
            if (is_local)
            {
                TeleportService.Log("INFO", "Setting teleport state to TELEPORT_LOCAL");
                SetTeleportState(ETeleportState.TELEPORT_LOCAL);
            }
            else
            {
                TeleportService.Log("INFO", "Non-local, setting teleport state to TELEPORT_START");
                SetTeleportState(ETeleportState.TELEPORT_START, display: true);

                // <FS:Ansariel> Draw Distance stepping; originally based on SpeedRez by Henri Beauchamp, licensed under LGPL
                if (mSnapshot.SettingBool("FSRenderFarClipStepping"))
                {
                    TeleportService.Op("draw_distance_step");
                }
                // </FS:Ansariel>
            }
            TeleportService.Op("ui_sound", JsonValue.Object().Set("name", "UISndTeleportOut"));

            TeleportService.Op("derender_reset");

            return true;
        }


        public bool HasRestartableFailedTeleportRequest()
        {
            return mTeleportRequest != null && mTeleportRequest.Status == LLTeleportRequest.EStatus.kFailed &&
                   mTeleportRequest.CanRestartTeleport();
        }

        public void RestartFailedTeleportRequest()
        {
            TeleportService.Log("INFO", "Agent wishes to restart failed teleport.");
            if (HasRestartableFailedTeleportRequest())
            {
                mTeleportRequest.Status = LLTeleportRequest.EStatus.kRestartPending;
                StartTeleportRequest();
            }
        }

        public void ClearTeleportRequest()
        {
            TeleportService.Op("voice_hidden", JsonValue.Object().Set("value", false));
            mTeleportRequest = null;
            mTPNeedsNeabyChatSeparator = false;
        }

        public void ResetForLogout()
        {
            mTeleportRequest = null;
            mTeleportCanceled = null;
            mTPNeedsNeabyChatSeparator = false;
            mIsMaturityRatingChangingDuringTeleport = false;
            mTeleportState = ETeleportState.TELEPORT_NONE;
        }

        public void SetMaturityRatingChangeDuringTeleport(int pMaturityRatingChange)
        {
            mIsMaturityRatingChangingDuringTeleport = true;
            mMaturityRatingChange = pMaturityRatingChange;
        }

        public void SheduleTeleportIM()
        {
            // is supposed to be called during teleport so we are still waiting for parcel
            mTPNeedsNeabyChatSeparator = true;
        }

        public bool HasPendingTeleportRequest()
        {
            return mTeleportRequest != null &&
                   (mTeleportRequest.Status == LLTeleportRequest.EStatus.kPending ||
                    mTeleportRequest.Status == LLTeleportRequest.EStatus.kRestartPending);
        }

        public void StartTeleportRequest()
        {
            TeleportService.Log("INFO", "Agent handling start teleport request.");
            TeleportService.Op("voice_hidden", JsonValue.Object().Set("value", true));
            if (HasPendingTeleportRequest())
            {
                mTeleportCanceled = null;
                if (!mSnapshot.MaturitySynced)
                {
                    TeleportService.Log("INFO", "Maturity preference not synced yet, setting teleport state to TELEPORT_PENDING");
                    SetTeleportState(ETeleportState.TELEPORT_PENDING, display: true);
                }
                else
                {
                    switch (mTeleportRequest.Status)
                    {
                        case LLTeleportRequest.EStatus.kPending:
                            mTeleportRequest.Status = LLTeleportRequest.EStatus.kStarted;
                            mTeleportRequest.StartTeleport(this);
                            break;
                        case LLTeleportRequest.EStatus.kRestartPending:
                            mTeleportRequest.Status = LLTeleportRequest.EStatus.kStarted;
                            mTeleportRequest.RestartTeleport(this);
                            break;
                    }
                }
            }
        }

        internal void OnMaturitySynced()
        {
            if (HasPendingTeleportRequest() && mTeleportState == ETeleportState.TELEPORT_PENDING) StartTeleportRequest();
        }

        public void HandleTeleportFinished()
        {
            TeleportService.Log("INFO", "Agent handling teleport finished.");
            if (mTPNeedsNeabyChatSeparator)
            {
                // parcel is ready at this point
                TeleportService.Op("nearby_chat_separator");
                mTPNeedsNeabyChatSeparator = false;
            }
            ClearTeleportRequest();
            mTeleportCanceled = null;
            TeleportService.Op("reset_early_appearance");
            if (mIsMaturityRatingChangingDuringTeleport)
            {
                // notify user that the maturity preference has been changed
                string maturityRating = TeleportStrings.AccessToString(mMaturityRatingChange).ToLowerInvariant();
                ClientNotifications.Add("PreferredMaturityChanged", JsonValue.Object().Set("RATING", maturityRating));
                mIsMaturityRatingChangingDuringTeleport = false;
            }

            if (mSnapshot.HasRegion)
            {
                TeleportService.Op("caps_after_teleport");
            }
            if (mSnapshot.SettingBool("SwitchToSharedEnvAfterTeleport", true))
            {
                TeleportService.Op("env_shared");
            }
        }

        public void HandleTeleportFailed()
        {
            TeleportService.Log("WARNING", "Agent handling teleport failure!");
            TeleportService.Op("voice_hidden", JsonValue.Object().Set("value", false));

            SetTeleportState(ETeleportState.TELEPORT_NONE);
            // Unlock the UI if the progress bar has been shown.
            //     gViewerWindow->setShowProgress(false);
            //     gTeleportDisplay = false;

            if (mTeleportRequest != null)
            {
                mTeleportRequest.Status = LLTeleportRequest.EStatus.kFailed;
            }
            if (mIsMaturityRatingChangingDuringTeleport)
            {
                // notify user that the maturity preference has been changed
                string maturityRating = TeleportStrings.AccessToString(mMaturityRatingChange).ToLowerInvariant();
                ClientNotifications.Add("PreferredMaturityChanged", JsonValue.Object().Set("RATING", maturityRating));
                mIsMaturityRatingChangingDuringTeleport = false;
            }

            mTPNeedsNeabyChatSeparator = false;

        }


        public void TeleportRequest(ulong region_handle, LLVector3 pos_local, LLVector3 look_at)
        {
            if (mSnapshot.HasRegion && TeleportCore(region_handle == mSnapshot.RegionHandle))
            {
                TeleportService.Log("INFO", "Sending TeleportLocationRequest: '" + region_handle + "':" + pos_local);
                TeleportService.SendMessage("TeleportLocationRequest", JsonValue.Object()
                    .Set("AgentData", Block(AgentData()))
                    .Set("Info", Block(JsonValue.Object()
                        .Set("RegionHandle", region_handle.ToString(CultureInfo.InvariantCulture))
                        .Set("Position", JsonValue.Vec(pos_local))
                        .Set("LookAt", JsonValue.Vec(look_at)))));
            }
        }

        public void TeleportViaLandmark(LLUUID landmark_asset_id, LLVector3d? landmarkPosGlobal = null)
        {
            // <FS:Ansariel> FIRE-21576: Prevent TPing home while still logging in if RLVa is enabled
            if (RlvTeleport.IsRlvEnabled() && !mSnapshot.StartupStarted)
            {
                return;
            }
            // </FS:Ansariel>

            if (RlvTeleport.IsRlvEnabled() &&
                ((landmark_asset_id.notNull()
                     ? RlvTeleport.HasBehaviour("tplm")
                     : RlvTeleport.HasBehaviour("tplm") && RlvTeleport.HasBehaviour("tploc")) ||
                 (RlvTeleport.HasBehaviour("unsit") && mSnapshot.Sitting)))
            {
                RlvTeleport.NotifyBlocked(RlvTeleport.BlockedTeleport);
                return;
            }
            // [/RLVa:KB]

            if (landmark_asset_id.isNull())
            {
                TeleportService.Op("reset_view", JsonValue.Object().Set("reset", true).Set("change_camera", false));
                // <FS:Ansariel> FIRE-7273: Typing does not stop after using Cmd Line tph
                // This might mean a local TP, so pro-actively stop typing
                TeleportService.Op("stop_typing");
            }
            mTeleportRequest = new LLTeleportRequestViaLandmark(landmark_asset_id, landmarkPosGlobal);
            StartTeleportRequest();
        }

        public void DoTeleportViaLandmark(LLUUID landmark_asset_id, LLVector3d? landmarkPosGlobal)
        {
            if (!mSnapshot.HasRegion)
            {
                TeleportService.Log("WARNING", "called when agent region is null");
                return;
            }

            bool is_local = false;
            if (landmarkPosGlobal.HasValue)
            {
                LLVector3d pos_global = landmarkPosGlobal.Value;
                is_local = mSnapshot.RegionHandle == ToRegionHandleGlobal((float)pos_global.X, (float)pos_global.Y);
            }

            if (TeleportCore(is_local))
            {
                TeleportService.Log("INFO", "Sending TeleportLandmarkRequest. Current region handle " + mSnapshot.RegionHandle +
                                            " region id " + mSnapshot.RegionId + " requested landmark id " + landmark_asset_id);
                TeleportService.SendMessage("TeleportLandmarkRequest", JsonValue.Object()
                    .Set("Info", Block(AgentData().Set("LandmarkID", landmark_asset_id))));
            }
        }

        public void TeleportViaLure(LLUUID lure_id, bool godlike)
        {
            mTeleportRequest = new LLTeleportRequestViaLure(lure_id, godlike);
            StartTeleportRequest();
        }

        public void DoTeleportViaLure(LLUUID lure_id, bool godlike)
        {
            if (mSnapshot.HasRegion && TeleportCore())
            {
                uint teleport_flags = 0x0;
                if (godlike)
                {
                    teleport_flags |= TeleportFlags.VIA_GODLIKE_LURE;
                    teleport_flags |= TeleportFlags.DISABLE_CANCEL;
                }
                else
                {
                    teleport_flags |= TeleportFlags.VIA_LURE;
                }

                TeleportService.Log("INFO", "Sending TeleportLureRequest. Current region handle " + mSnapshot.RegionHandle +
                                            " region id " + mSnapshot.RegionId + " lure id " + lure_id);
                TeleportService.SendMessage("TeleportLureRequest", JsonValue.Object()
                    .Set("Info", Block(AgentData().Set("LureID", lure_id).Set("TeleportFlags", teleport_flags))));
            }
        }


        public void TeleportCancel()
        {
            if (!HasPendingTeleportRequest())
            {
                if (mSnapshot.HasRegion)
                {
                    TeleportService.Log("INFO", "Sending TeleportCancel");
                    TeleportService.SendMessage("TeleportCancel", JsonValue.Object().Set("Info", Block(AgentData())));
                }
                mTeleportCanceled = mTeleportRequest;
            }
            ClearTeleportRequest();
            SetTeleportState(ETeleportState.TELEPORT_NONE);
        }

        public bool CanRestoreCanceledTeleport() => mTeleportCanceled != null;

        public void RestoreCanceledTeleportRequest()
        {
            if (mTeleportCanceled != null)
            {
                TeleportService.Log("INFO", "Restoring canceled teleport request, setting state to TELEPORT_REQUESTED");
                mTeleportRequest = mTeleportCanceled;
                mTeleportCanceled = null;
                SetTeleportState(ETeleportState.TELEPORT_REQUESTED, display: true, displayTimerReset: true);
            }
        }


        public void TeleportViaLocation(LLVector3d pos_global)
        {
            // [RLVa:KB] - Checked: RLVa-2.0.0
            if (RlvTeleport.IsRlvEnabled() && !RlvTeleport.IsForceTp())
            {
                if (!mSnapshot.StartupStarted)
                {
                    return;
                }

                if (RlvTeleport.IsLocalTp(pos_global) ? !RlvTeleport.CanTeleportToLocal(pos_global) : !RlvTeleport.CanTeleportToLocation())
                {
                    RlvTeleport.NotifyBlocked(RlvTeleport.BlockedTeleport);
                    return;
                }

                if (RlvTeleport.CurrentCommandIsTpTo)
                {
                    RlvTeleport.SetCanCancelTp(false);
                }
            }
            // [/RLVa:KB]

            mTeleportRequest = new LLTeleportRequestViaLocation(pos_global);
            StartTeleportRequest();
        }

        public void DoTeleportViaLocation(LLVector3d pos_global)
        {
            if (!mSnapshot.HasRegion)
            {
                return;
            }
            // <FS:Beq> FIRE-30534 Var Region tp / map locaton fixes
            LLVector3d region_origin = mSnapshot.RegionOriginGlobal;
            LLVector3 pos_local;
            ulong handle = ToRegionHandle(pos_global, region_origin, mSnapshot.RegionWidth);
            bool is_local = mSnapshot.RegionHandle == handle;
            if (is_local)
            {
                pos_local = new LLVector3(
                    (float)(pos_global.X - region_origin.X),
                    (float)(pos_global.Y - region_origin.Y),
                    (float)pos_global.Z);
                TeleportService.Log("INFO", "Local in-region TP: pos_global " + LLTeleportRequestViaLocation.Fmt(pos_global) +
                                            " region " + LLTeleportRequestViaLocation.Fmt(region_origin) +
                                            " local " + pos_local + " region_handle " + handle);
            }
            else
            {
                // determine non-local region location as best we can using global coords
                // In SL we have uniform region size. This is normal.
                // In opensim the handle will resolve to a 256m quantised world tile which the server maps back to a region
                // it "should" also compensate for the local coords. Handle has been "correctly" determined already so we use global % 256
                const float width = 256f;
                pos_local = new LLVector3(
                    (float)pos_global.X % width,
                    (float)pos_global.Y % width,
                    (float)pos_global.Z);
                TeleportService.Log("INFO", "Non-local TP: pos_global " + LLTeleportRequestViaLocation.Fmt(pos_global) +
                                            " region " + LLTeleportRequestViaLocation.Fmt(region_origin) +
                                            " local " + pos_local + " region_handle " + handle);
            }

            if (TeleportCore(is_local)) // Rather a pointless if as teleportCore currently always returns true
            {
                // send the message
                LLVector3 look_at = new LLVector3(pos_local.X + 1, pos_local.Y, pos_local.Z);
                TeleportService.SendMessage("TeleportLocationRequest", JsonValue.Object()
                    .Set("AgentData", Block(AgentData()))
                    .Set("Info", Block(JsonValue.Object()
                        .Set("RegionHandle", handle.ToString(CultureInfo.InvariantCulture))
                        .Set("Position", JsonValue.Vec(pos_local))
                        .Set("LookAt", JsonValue.Vec(look_at)))));
                TeleportService.Log("INFO", "Sending deprecated TeleportLocationRequest. pos_global " +
                                            LLTeleportRequestViaLocation.Fmt(pos_global) + " pos_local " + look_at +
                                            " region_handle " + handle);
                // </FS:Beq>
            }
            // <FS:TT> Client LSL Bridge
            // </FS:TT>
        }

        public void TeleportViaLocationLookAt(LLVector3d pos_global, LLVector3 look_at, LLVector3 cameraAtAxis)
        {
            if (RlvTeleport.IsRlvEnabled() && !RlvTeleport.IsForceTp())
            {
                if (!mSnapshot.StartupStarted)
                {
                    return;
                }

                if (RlvTeleport.IsLocalTp(pos_global) ? !RlvTeleport.CanTeleportToLocal(pos_global) : !RlvTeleport.CanTeleportToLocation())
                {
                    RlvTeleport.NotifyBlocked(RlvTeleport.BlockedTeleport);
                    return;
                }

                if (RlvTeleport.CurrentCommandIsTpTo)
                {
                    RlvTeleport.SetCanCancelTp(false);
                }
            }

            mTeleportRequest = new LLTeleportRequestViaLocationLookAt(pos_global, IsExactlyZero(look_at) ? cameraAtAxis : look_at);
            StartTeleportRequest();
        }

        public void DoTeleportViaLocationLookAt(LLVector3d pos_global, LLVector3 look_at)
        {
            TeleportService.Op("keeps_look_at", JsonValue.Object()
                .Set("value", IsExactlyZero(look_at)).Set("focus_off_avatar", true));

            ulong region_handle = mSnapshot.HasRegion
                ? ToRegionHandle(pos_global, mSnapshot.RegionOriginGlobal, mSnapshot.RegionWidth)
                : ToRegionHandle(pos_global);
            // Beq Note: if region_handle was obtained to the nearest 256m tile map lookup might give us a better result.

            LLVector3d origin = FromRegionHandle(region_handle);
            LLVector3 pos_within_target_region = new LLVector3(
                (float)(pos_global.X - origin.X), (float)(pos_global.Y - origin.Y), (float)(pos_global.Z - origin.Z));
            TeleportRequest(region_handle, pos_within_target_region, look_at);

            // <FS:TT> Client LSL Bridge
            // </FS:TT>
        }


        internal JsonValue AgentData() =>
            JsonValue.Object().Set("AgentID", mSnapshot.AgentId).Set("SessionID", mSnapshot.SessionId);

        internal static JsonValue Block(JsonValue fields) => JsonValue.Array().Add(fields);

        private static bool IsExactlyZero(LLVector3 v) => v.X == 0f && v.Y == 0f && v.Z == 0f;

        public static ulong ToRegionHandle(uint x_origin, uint y_origin) => ((ulong)x_origin << 32) | y_origin;

        public static ulong ToRegionHandle(LLVector3d pos_global, LLVector3d agent_region_origin, float width)
        {
            uint global_x = (uint)pos_global.X;
            uint global_y = (uint)pos_global.Y;
            uint agent_region_origin_x = (uint)agent_region_origin.X;
            uint agent_region_origin_y = (uint)agent_region_origin.Y;

            if (agent_region_origin_x < global_x && (agent_region_origin_x + width) > global_x &&
                agent_region_origin_y < global_y && (agent_region_origin_y + width) > global_y)
            {
                // target is local to current region we can make a more informed guess
                return ToRegionHandle(agent_region_origin_x, agent_region_origin_y);
            }
            // fallback to legacy 256m tile-based guess and let the region server / map work it out.
            global_x -= global_x % 256;
            global_y -= global_y % 256;
            return ToRegionHandle(global_x, global_y);
        }

        public static ulong ToRegionHandle(LLVector3d pos_global)
        {
            uint global_x = (uint)pos_global.X;
            global_x -= global_x % 256;
            uint global_y = (uint)pos_global.Y;
            global_y -= global_y % 256;
            return ToRegionHandle(global_x, global_y);
        }

        public static ulong ToRegionHandleGlobal(float x_global, float y_global)
        {
            uint x_origin = (uint)x_global;
            x_origin -= x_origin % 256;
            uint y_origin = (uint)y_global;
            y_origin -= y_origin % 256;
            return ToRegionHandle(x_origin, y_origin);
        }

        public static LLVector3d FromRegionHandle(ulong handle) =>
            new LLVector3d((uint)(handle >> 32), (uint)(handle & 0xFFFFFFFF), 0);


        internal JsonValue Status() => JsonValue.Object()
            .Set("pending", HasPendingTeleportRequest())
            .Set("restartable_failed", mTeleportRequest != null &&
                                       mTeleportRequest.Status == LLTeleportRequest.EStatus.kFailed &&
                                       mTeleportRequest.CanRestartQuiet)
            .Set("failed", mTeleportRequest != null && mTeleportRequest.Status == LLTeleportRequest.EStatus.kFailed)
            .Set("can_restore_canceled", CanRestoreCanceledTeleport())
            .Set("request", mTeleportRequest != null ? mTeleportRequest.Kind : "");
    }
}
