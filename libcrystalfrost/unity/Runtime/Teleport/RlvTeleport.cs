// libcrystalfrost - the RLVa teleport checks (port/rlvactions.cpp, rlvhandler.cpp/.h, rlvcommon.cpp), over the raw
// behaviour and exception lists of the agent snapshot ("rlv":{"behaviours":[{"name","option","object"}],
// "exceptions":[...]}). A "_sec" name is the strict variant of its behaviour (RlvCommand::isStrict()).
// RLVa itself (commands, the behaviour dictionary, @tpto) stays in the library; only these checks moved.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Globalization;

namespace CrystalFrost.Runtime.Teleport
{
    public enum ERlvExceptionCheck { Default, Strict, Permissive }

    public static class RlvTeleport
    {
        // rlvdefines.h
        public const float RLV_MODIFIER_TPLOCAL_DEFAULT = 1.5f;
        public const float RLV_MODIFIER_TPLOCAL_MAX = 256f;
        public const float RLV_MODIFIER_SITTP_DEFAULT = 1.5f;

        // rlvstringkeys (rlvdefines.h)
        public const string BlockedTeleport = "blocked_teleport";
        public const string BlockedTeleportOffer = "blocked_teleport_offer";
        public const string BlockedTpLureRequestRemote = "blocked_tplurerequest_remote";
        public const string HiddenGeneric = "hidden_generic";

        // rlvhelper.cpp RlvBehaviourDictionary: the behaviours the teleport checks read that carry BHVR_STRICT
        private static readonly HashSet<string> sHasStrict = new HashSet<string>
        {
            "accepttp", "accepttprequest", "recvim", "recvimfrom", "tplure", "tprequest",
        };

        internal static AgentSnapshot Snapshot;

        /// <summary>
        /// RlvHandler::getCurrentObject(): the object whose command is being processed. The library's @tpto passes it
        /// with the request ("rlv_object"); null outside a command.
        /// </summary>
        internal static LLUUID CurrentObject;
        /// <summary>RlvHandler::getCurrentCommand() is @tpto (the request's "rlv_command":"tpto").</summary>
        internal static bool CurrentCommandIsTpTo;

        private static string Base(string name, out bool strict)
        {
            strict = name.EndsWith("_sec", StringComparison.Ordinal);
            return strict ? name.Substring(0, name.Length - 4) : name;
        }

        // rlvactions.cpp RlvActions::isRlvEnabled()
        public static bool IsRlvEnabled() => Snapshot != null && Snapshot.RlvEnabled;

        // rlvhandler.h RlvHandler::hasBehaviour(ERlvBehaviour)
        public static bool HasBehaviour(string bhvr)
        {
            if (Snapshot == null) return false;
            foreach (JsonValue b in Snapshot.Rlv["behaviours"].Items)
            {
                if (Base(b["name"].AsString(), out _) == bhvr) return true;
            }
            return false;
        }

        // rlvhandler.cpp RlvHandler::hasBehaviourExcept(eBhvr, strOption, idObj) with an empty option
        public static bool HasBehaviourExcept(string bhvr, LLUUID idObj)
        {
            if (Snapshot == null) return false;
            foreach (JsonValue b in Snapshot.Rlv["behaviours"].Items)
            {
                if (Base(b["name"].AsString(), out _) == bhvr && b["object"].AsUUID() != idObj) return true;
            }
            return false;
        }

        // rlvhelper.cpp RlvObject::hasBehaviour(eBehaviour, fStrictOnly), per object
        private static List<LLUUID> ObjectsWith(string bhvr, bool strictOnly)
        {
            var list = new List<LLUUID>();
            foreach (JsonValue b in Snapshot.Rlv["behaviours"].Items)
            {
                string name = Base(b["name"].AsString(), out bool strict);
                if (name != bhvr || b["option"].AsString().Length != 0 || (strictOnly && !strict)) continue;
                LLUUID obj = b["object"].AsUUID();
                if (!list.Contains(obj)) list.Add(obj);
            }
            return list;
        }

        // rlvhandler.cpp RlvHandler::isException()
        public static bool IsException(string bhvr, string option, ERlvExceptionCheck eCheckType = ERlvExceptionCheck.Default)
        {
            if (Snapshot == null) return false;
            // We need to "strict check" exceptions only if: the restriction is actually in place *and* (isPermissive(eBhvr) == false)
            if (eCheckType == ERlvExceptionCheck.Default)
                eCheckType = (HasBehaviour(bhvr) && !IsPermissive(bhvr)) ? ERlvExceptionCheck.Strict : ERlvExceptionCheck.Permissive;

            List<LLUUID> objList = null;
            if (eCheckType == ERlvExceptionCheck.Strict)
            {
                // If we're "strict checking" then we need the UUID of every object that currently has 'eBhvr' restricted
                objList = ObjectsWith(bhvr, !HasBehaviour("permissive"));
            }

            foreach (JsonValue e in Snapshot.Rlv["exceptions"].Items)
            {
                if (Base(e["name"].AsString(), out _) != bhvr) continue;
                if (!OptionEquals(e["option"].AsString(), option)) continue;
                // For permissive checks we just return on the very first match
                if (eCheckType == ERlvExceptionCheck.Permissive) return true;
                // For strict checks we don't return until the list is empty (every object with 'eBhvr' restricted also contains the exception)
                objList.Remove(e["object"].AsUUID());
                if (objList.Count == 0) return true;
            }
            return false;
        }

        public static bool IsException(string bhvr, LLUUID id, ERlvExceptionCheck eCheckType = ERlvExceptionCheck.Default) =>
            IsException(bhvr, id.ToString(), eCheckType);

        // RlvExceptionOption equality: a UUID option compares as a UUID, anything else as text
        private static bool OptionEquals(string a, string b)
        {
            if (LLUUID.TryParse(a, out LLUUID ua) && LLUUID.TryParse(b, out LLUUID ub)) return ua == ub;
            return string.Equals(a, b, StringComparison.Ordinal);
        }

        // rlvhandler.cpp RlvHandler::isPermissive()
        public static bool IsPermissive(string bhvr)
        {
            return sHasStrict.Contains(bhvr)
                ? !(HasBehaviour("permissive") || IsException("permissive", bhvr, ERlvExceptionCheck.Permissive))
                : true;
        }

        // RlvBehaviourModifier with RlvBehaviourModifierCompMin: the smallest value the active commands set
        // (@sittp:<dist>=n), the default when none sets one
        private static float ModifierMin(string bhvr, float fallback)
        {
            float value = float.MaxValue;
            bool any = false;
            foreach (JsonValue b in Snapshot.Rlv["behaviours"].Items)
            {
                if (Base(b["name"].AsString(), out _) != bhvr) continue;
                if (float.TryParse(b["option"].AsString(), NumberStyles.Float, CultureInfo.InvariantCulture, out float f))
                {
                    value = Math.Min(value, f);
                    any = true;
                }
            }
            return any ? value : fallback;
        }

        // rlvactions.cpp RlvActions::canStand()
        public static bool CanStand()
        {
            // NOTE: return false only if we're @unsit=n restricted and the avie is currently sitting on something and true for everything else
            return !HasBehaviour("unsit") || !Snapshot.Sitting;
        }

        // rlvactions.cpp RlvActions::canStand(idRlvObjExcept)
        public static bool CanStand(LLUUID idRlvObjExcept)
        {
            // NOTE: must match generic function above
            return !HasBehaviourExcept("unsit", idRlvObjExcept) || !Snapshot.Sitting;
        }

        // rlvactions.cpp RlvActions::canAcceptTpOffer()
        public static bool CanAcceptTpOffer(LLUUID idSender) =>
            (!HasBehaviour("tplure") || IsException("tplure", idSender)) && CanStand();

        // rlvactions.cpp RlvActions::autoAcceptTeleportOffer()
        public static bool AutoAcceptTeleportOffer(LLUUID idSender) =>
            (idSender.notNull() && IsException("accepttp", idSender)) || HasBehaviour("accepttp");

        // rlvactions.cpp RlvActions::canAcceptTpRequest()
        public static bool CanAcceptTpRequest(LLUUID idSender) =>
            !HasBehaviour("tprequest") || IsException("tprequest", idSender);

        // rlvactions.cpp RlvActions::autoAcceptTeleportRequest()
        public static bool AutoAcceptTeleportRequest(LLUUID idRequester) =>
            (idRequester.notNull() && IsException("accepttprequest", idRequester)) || HasBehaviour("accepttprequest");

        // rlvactions.cpp RlvActions::canReceiveIM()
        public static bool CanReceiveIM(LLUUID idSender)
        {
            // User can receive an IM from "sender" (could be an agent or a group) if:
            //   - not generally restricted from receiving IMs (or the sender is an exception or inside the exclusion range)
            //   - not specifically restricted from receiving an IM from the sender
            // CF-PORT-NEXT(RLVA): rlvCheckAvatarIMDistance (@recvimdistmin/max) needs the avatar positions; it is
            //                     taken as "outside the range" here
            return !IsRlvEnabled() ||
                   ((!HasBehaviour("recvim") || IsException("recvim", idSender)) &&
                    (!HasBehaviour("recvimfrom") || !IsException("recvimfrom", idSender)));
        }

        // rlvactions.cpp RlvActions::canTeleportToLocal()
        public static bool CanTeleportToLocal(LLVector3d posGlobal)
        {
            // User can initiate a local teleport if:
            //   - can stand up (or isn't sitting)
            //   - not restricted from "sit teleporting" (or the destination is within the allowed xyz-radius)
            //   - not restricted from teleporting locally (or the destination is within the allowed xyz-radius)
            // NOTE: if we're teleporting due to an active command we should disregard any restrictions from the same object
            LLUUID idRlvObjExcept = CurrentObject;
            bool fCanTeleport = CanStand(idRlvObjExcept);
            if (fCanTeleport && HasBehaviourExcept("sittp", idRlvObjExcept))
            {
                float nDistSq = (float)(posGlobal - Snapshot.PositionGlobal).magVecSquared();
                float nSitTpDist = ModifierMin("sittp", RLV_MODIFIER_SITTP_DEFAULT);
                fCanTeleport = nDistSq < nSitTpDist * nSitTpDist;
            }
            if (fCanTeleport && HasBehaviourExcept("tplocal", idRlvObjExcept))
            {
                // <FS:Trish> @tplocal distance is measured in 3D like RLV (and @sittp), so it can't be bypassed by teleporting straight up
                float nDistSq = (float)(posGlobal - Snapshot.PositionGlobal).magVecSquared();
                // <FS:Trish> FIRE-37059 RLV_MODIFIER_TPLOCAL_DEFAULT is now the usual 1.5m RLVa default
                float nTpLocalDist = Math.Min(ModifierMin("tplocal", RLV_MODIFIER_TPLOCAL_DEFAULT), RLV_MODIFIER_TPLOCAL_MAX);
                fCanTeleport = nDistSq < nTpLocalDist * nTpLocalDist;
            }
            return fCanTeleport;
        }

        // rlvactions.cpp RlvActions::canTeleportToLocation()
        public static bool CanTeleportToLocation()
        {
            // NOTE: if we're teleporting due to an active command we should disregard any restrictions from the same object
            LLUUID idRlvObjExcept = CurrentObject;
            return !HasBehaviourExcept("tploc", idRlvObjExcept) && CanStand(idRlvObjExcept);
        }

        // rlvactions.cpp RlvActions::isLocalTp()
        public static bool IsLocalTp(LLVector3d posGlobal)
        {
            LLVector3d agent = Snapshot.PositionGlobal;
            float dx = (float)posGlobal.X - (float)agent.X, dy = (float)posGlobal.Y - (float)agent.Y;
            float nDistSq = dx * dx + dy * dy;
            // <FS:Trish> FIRE-37059 RLV_MODIFIER_TPLOCAL_DEFAULT is now the usual 1.5m RLVa default
            return nDistSq < RLV_MODIFIER_TPLOCAL_MAX * RLV_MODIFIER_TPLOCAL_MAX;
        }

        // rlvhandler.h RlvHandler::getCanCancelTp()
        public static bool GetCanCancelTp() => Snapshot == null || Snapshot.RlvCanCancelTp;

        // rlvhandler.h RlvHandler::setCanCancelTp(): RLVa state, so the library keeps it
        public static void SetCanCancelTp(bool value) =>
            TeleportService.Op("rlv_set_can_cancel_tp", JsonValue.Object().Set("value", value));

        // rlvcommon.h RlvUtil::isForceTp() (a request from @tpto may carry "force_tp")
        internal static bool ForceTpOverride;
        public static bool IsForceTp() => ForceTpOverride || (Snapshot != null && Snapshot.RlvForceTp);

        // rlvcommon.cpp RlvUtil::notifyBlocked(strNotifcation, sdArgs, fLogToChat = false)
        public static void NotifyBlocked(string key, JsonValue args = null, bool fLogToChat = false)
        {
            string strMsg = TeleportStrings.Format(TeleportStrings.Rlv(key), args);
            JsonValue sdNotify = JsonValue.Object().Set("MESSAGE", strMsg);
            if (!fLogToChat)
                ClientNotifications.Add("SystemMessageTip", sdNotify);
            else
                ClientNotifications.Add("ChatSystemMessageTip", sdNotify);
        }

        // rlvcommon.cpp RlvUtil::sendBusyMessage(): pack_instant_message(..., IM_DO_NOT_DISTURB_AUTO_RESPONSE, idSession)
        public static void SendBusyMessage(LLUUID idTo, string strMsg, LLUUID idSession = default)
        {
            TeleportService.ImReply(idTo, strMsg, ImDialog.IM_DO_NOT_DISTURB_AUTO_RESPONSE, idSession);
        }
    }
}
