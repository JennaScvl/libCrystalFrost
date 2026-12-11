// libcrystalfrost - teleport offers and requests received: the IM_LURE_USER / IM_TELEPORT_REQUEST and
// IM_GODLIKE_LURE_USER branches of LLIMProcessing::processNewMessage (newview/llimprocessing.cpp; the library's copy
// port/llimprocessing.cpp) with parse_lure_bucket and teleport_region_info_cb, and their notification callbacks from
// llviewermessage.cpp (port/cf_im_messages.cpp): lure_callback, mature_lure_callback, teleport_request_callback.
// The library forwards the whole ImprovedInstantMessage (cf::msgapi::forward) where Firestorm's switch reaches these
// cases, with the prologue's decisions in "cf":{...}. Sending offers (handle_lure / send_lures) stays native: the
// "send_lures" op.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using System.Globalization;

namespace CrystalFrost.Runtime.Teleport
{
    /// <summary>llinstantmessage.h EInstantMessage (the values the teleport port uses).</summary>
    public static class ImDialog
    {
        public const int IM_NOTHING_SPECIAL = 0;
        public const int IM_DO_NOT_DISTURB_AUTO_RESPONSE = 20;
        public const int IM_LURE_USER = 22;
        public const int IM_LURE_ACCEPTED = 23;
        public const int IM_LURE_DECLINED = 24;
        public const int IM_GODLIKE_LURE_USER = 25;
        public const int IM_TELEPORT_REQUEST = 26;
    }

    public sealed class LureOffers
    {
        private readonly AgentSnapshot gSnapshot;
        private readonly LLAgentTeleport gAgent;

        // teleport_region_info_cb continuations waiting for the library's SLURL (LLLandmarkActions::getSLURLfromPosGlobal)
        private sealed class SlurlWait
        {
            public JsonValue Args, Payload;
            public LLUUID FromId, SessionId;
            public bool CanUserAccessDstRegion, DoesUserRequireMaturityIncrease;
            public Dictionary<LLUUID, string> Names;
        }

        private readonly Dictionary<long, SlurlWait> mSlurlWaits = new Dictionary<long, SlurlWait>();
        private long mNextToken;

        public LureOffers(AgentSnapshot snapshot, LLAgentTeleport agent)
        {
            gSnapshot = snapshot;
            gAgent = agent;
        }

        private static JsonValue Field(JsonValue msg, string block, string field) => msg["blocks"][block][0][field];

        /// <summary>A forwarded ImprovedInstantMessage; false when its dialog is not one of the moved ones.</summary>
        public bool Dispatch(JsonValue msg)
        {
            if (msg["name"].AsString() != "ImprovedInstantMessage") return false;
            int dialog = Field(msg, "MessageBlock", "Dialog").AsInt();
            if (dialog != ImDialog.IM_LURE_USER && dialog != ImDialog.IM_TELEPORT_REQUEST &&
                dialog != ImDialog.IM_GODLIKE_LURE_USER)
            {
                return false;
            }

            JsonValue cf = msg["cf"];
            LLUUID from_id = Field(msg, "AgentData", "AgentID").AsUUID();
            LLUUID session_id = Field(msg, "MessageBlock", "ID").AsUUID();
            // the prologue's message and name (it may have cleaned / filtered them) when the library sends them
            string message = cf.Has("message") ? cf["message"].AsString() : Field(msg, "MessageBlock", "Message").AsString();
            string name = cf.Has("from_name") ? cf["from_name"].AsString() : Field(msg, "MessageBlock", "FromAgentName").AsString();
            byte[] binary_bucket = Field(msg, "MessageBlock", "BinaryBucket").AsBytes();

            if (dialog == ImDialog.IM_GODLIKE_LURE_USER)
                ProcessGodlikeLure(from_id, session_id, name, message, binary_bucket);
            else
                ProcessLureOrRequest(dialog, from_id, session_id, name, message, binary_bucket, cf);
            return true;
        }

        // llimprocessing.cpp parse_lure_bucket()
        private static bool ParseLureBucket(string bucket, out ulong region_handle, out LLVector3 pos,
            out LLVector3 look_at, out int region_access)
        {
            region_handle = 0;
            pos = LLVector3.zero;
            look_at = LLVector3.zero;
            region_access = SimAccess.MIN;

            // tokenize the bucket (boost::char_separator "|", keep_empty_tokens)
            string[] tokens = bucket.Split('|');
            int gx, gy, rx, ry, rz, lx, ly, lz;
            try
            {
                if (tokens.Length < 8) throw new FormatException();
                gx = int.Parse(tokens[0], NumberStyles.Integer, CultureInfo.InvariantCulture);
                gy = int.Parse(tokens[1], NumberStyles.Integer, CultureInfo.InvariantCulture);
                rx = int.Parse(tokens[2], NumberStyles.Integer, CultureInfo.InvariantCulture);
                ry = int.Parse(tokens[3], NumberStyles.Integer, CultureInfo.InvariantCulture);
                rz = int.Parse(tokens[4], NumberStyles.Integer, CultureInfo.InvariantCulture);
                lx = int.Parse(tokens[5], NumberStyles.Integer, CultureInfo.InvariantCulture);
                ly = int.Parse(tokens[6], NumberStyles.Integer, CultureInfo.InvariantCulture);
                lz = int.Parse(tokens[7], NumberStyles.Integer, CultureInfo.InvariantCulture);
            }
            catch (Exception)
            {
                TeleportService.Log("WARNING", "Couldn't parse lure bucket.");
                return false;
            }
            // Grab region access
            region_access = SimAccess.MIN;
            if (tokens.Length > 8)
            {
                string access_str = tokens[8].Trim();
                if (access_str == "A") region_access = SimAccess.ADULT;
                else if (access_str == "M") region_access = SimAccess.MATURE;
                else if (access_str == "PG") region_access = SimAccess.PG;
            }

            pos = new LLVector3(rx, ry, rz);
            look_at = new LLVector3(lx, ly, lz);

            region_handle = LLAgentTeleport.ToRegionHandle(unchecked((uint)gx), unchecked((uint)gy));
            return true;
        }

        // the maturity switch shared by both branches of processNewMessage
        private void MaturityChecks(int region_access, ref bool canUserAccessDstRegion, ref bool doesUserRequireMaturityIncrease)
        {
            if (gSnapshot.IsGodlike) return;
            switch (region_access)
            {
                case SimAccess.MIN:
                case SimAccess.PG:
                    break;
                case SimAccess.MATURE:
                    if (gSnapshot.IsTeen)
                    {
                        canUserAccessDstRegion = false;
                    }
                    else if (gSnapshot.PrefersPG)
                    {
                        doesUserRequireMaturityIncrease = true;
                    }
                    break;
                case SimAccess.ADULT:
                    if (!gSnapshot.IsAdult)
                    {
                        canUserAccessDstRegion = false;
                    }
                    else if (!gSnapshot.PrefersAdult)
                    {
                        doesUserRequireMaturityIncrease = true;
                    }
                    break;
            }
        }

        // llimprocessing.cpp LLIMProcessing::processNewMessage(), case IM_LURE_USER / IM_TELEPORT_REQUEST
        private void ProcessLureOrRequest(int dialog, LLUUID from_id, LLUUID session_id, string name, string message,
            byte[] binary_bucket, JsonValue cf)
        {
            bool is_muted = cf["is_muted"].AsBool();
            bool is_friend = cf["is_friend"].AsBool();
            bool is_do_not_disturb = cf.Has("is_do_not_disturb") ? cf["is_do_not_disturb"].AsBool() : gSnapshot.DoNotDisturb;
            bool is_autorespond = cf["is_autorespond"].AsBool();
            bool is_autorespond_nonfriends = cf["is_autorespond_nonfriends"].AsBool();
            bool is_afk = cf["is_afk"].AsBool();
            // <FS:PP> FIRE-1245: Option to block/reject teleport offers
            bool is_rejecting_tp_offers = cf.Has("is_rejecting_tp_offers")
                ? cf["is_rejecting_tp_offers"].AsBool()
                : gSnapshot.SettingBool("FSRejectTeleportOffersMode");
            bool FSDontRejectTeleportOffersFromFriends = gSnapshot.SettingBool("FSDontRejectTeleportOffersFromFriends");
            bool FSSendAwayAvatarResponse = gSnapshot.SettingBool("FSSendAwayAvatarResponse");

            // [RLVa:KB] - Checked: RLVa-1.4.9
            // If we auto-accept the offer/request then this will override DnD status (but we'll still let the other party know later)
            bool fRlvAutoAccept = RlvTeleport.IsRlvEnabled() &&
                ((dialog == ImDialog.IM_LURE_USER && RlvTeleport.AutoAcceptTeleportOffer(from_id)) ||
                 (dialog == ImDialog.IM_TELEPORT_REQUEST && RlvTeleport.AutoAcceptTeleportRequest(from_id)));
            // [/RLVa:KB]

            if (is_muted)
            {
                return;
            }
            // <FS:PP> FIRE-1245: Option to block/reject teleport offers
            else if ((is_rejecting_tp_offers && (!FSDontRejectTeleportOffersFromFriends || (FSDontRejectTeleportOffersFromFriends && !is_friend))) &&
                     !fRlvAutoAccept)
            {
                SendRejectingTpOffersMessage(from_id);
            }
            // </FS:PP>
            else
            {
                // <FS:Ansariel> FS autoresponse feature
                // [RLVa:KB] - Checked: RLVa-1.4.9
                if (!fRlvAutoAccept)
                // [/RLVa:KB]
                {
                    string response = GetAutoresponseTextForAvatar(from_id, is_do_not_disturb, is_autorespond,
                        is_autorespond_nonfriends, is_afk, FSSendAwayAvatarResponse, is_friend, cf);

                    if (response.Length != 0)
                    {
                        TeleportService.ImReply(from_id, response, ImDialog.IM_DO_NOT_DISTURB_AUTO_RESPONSE, LLUUID.Null);
                    }
                }
                // </FS:Ansariel> FS autoresponse feature

                ulong region_handle = 0;
                LLVector3 pos = LLVector3.zero;
                int region_access = SimAccess.MIN;
                string region_info = JsonValue.BytesToString(binary_bucket);
                string region_access_str = "";
                string region_access_icn = "";
                string region_access_lc = "";

                bool canUserAccessDstRegion = true;
                bool doesUserRequireMaturityIncrease = false;

                // Do not parse the (empty) lure bucket for TELEPORT_REQUEST
                if (dialog != ImDialog.IM_TELEPORT_REQUEST &&
                    ParseLureBucket(region_info, out region_handle, out pos, out _, out region_access))
                {
                    region_access_str = TeleportStrings.AccessToString(region_access);
                    region_access_icn = TeleportStrings.AccessIcon(region_access);
                    region_access_lc = region_access_str.ToLowerInvariant();

                    MaturityChecks(region_access, ref canUserAccessDstRegion, ref doesUserRequireMaturityIncrease);
                }

                // [RLVa:KB] - Checked: RLVa-1.4.9
                if (RlvTeleport.IsRlvEnabled())
                {
                    if ((dialog == ImDialog.IM_LURE_USER && !RlvTeleport.CanAcceptTpOffer(from_id)) ||
                        (dialog == ImDialog.IM_TELEPORT_REQUEST && !RlvTeleport.CanAcceptTpRequest(from_id)))
                    {
                        RlvTeleport.SendBusyMessage(from_id, TeleportStrings.Rlv(RlvTeleport.BlockedTpLureRequestRemote));
                        if (is_do_not_disturb)
                            SendDoNotDisturbMessage(from_id, cf);
                        return;
                    }

                    // Censor message if: 1) restricted from receiving IMs from the sender, or 2) teleport offer/request and @showloc=n restricted
                    if (!RlvTeleport.CanReceiveIM(from_id) ||
                        (RlvTeleport.HasBehaviour("showloc") &&
                         (dialog == ImDialog.IM_LURE_USER || dialog == ImDialog.IM_TELEPORT_REQUEST)))
                    {
                        message = TeleportStrings.Rlv(RlvTeleport.HiddenGeneric);
                    }
                }
                // [/RLVa:KB]

                JsonValue args = JsonValue.Object();
                // [SL:KB] - Patch: UI-Notifications | Checked: 2011-04-11 (Catznip-2.5.0a)
                args.Set("NAME_LABEL", "secondlife:///app/agent/" + from_id + "/completename");
                args.Set("NAME_SLURL", "secondlife:///app/agent/" + from_id + "/about");
                args.Set("MESSAGE", message);
                args.Set("MATURITY_STR", region_access_str);
                args.Set("MATURITY_ICON", region_access_icn);
                args.Set("REGION_CONTENT_MATURITY", region_access_lc);
                JsonValue payload = JsonValue.Object()
                    .Set("from_id", from_id)
                    .Set("lure_id", session_id)
                    .Set("godlike", false)
                    .Set("region_maturity", region_access);
                var names = new Dictionary<LLUUID, string> { { from_id, name } };

                // <FS:Ansariel> FIRE-6786: Always show teleport location in teleport offer
                if (dialog == ImDialog.IM_LURE_USER && (!RlvTeleport.IsRlvEnabled() || !fRlvAutoAccept) && gSnapshot.InSecondLife)
                {
                    LLVector3d pos_global = LLAgentTeleport.FromRegionHandle(region_handle);
                    pos_global = new LLVector3d(pos_global.X + pos.X, pos_global.Y + pos.Y, pos_global.Z + pos.Z);
                    // LLLandmarkActions::getSLURLfromPosGlobal(pos_global, teleport_region_info_cb ...): the library
                    // resolves the region name and answers with the {"op":"slurl"} request
                    long token = ++mNextToken;
                    mSlurlWaits[token] = new SlurlWait
                    {
                        Args = args, Payload = payload, FromId = from_id, SessionId = session_id,
                        CanUserAccessDstRegion = canUserAccessDstRegion,
                        DoesUserRequireMaturityIncrease = doesUserRequireMaturityIncrease,
                        Names = names,
                    };
                    TeleportService.Op("slurl_from_pos_global", JsonValue.Object()
                        .Set("pos_global", JsonValue.Vec(pos_global)).Set("token", token));
                    return;
                }
                // </FS:Ansariel>

                if (!canUserAccessDstRegion)
                {
                    // LLPostponedNotification::add<LLPostponedOfferNotification>(params, from_id, false): the name is known
                    ClientNotifications.Add("TeleportOffered_MaturityBlocked", args, payload, null, names);
                    SendSimpleIm(from_id, TeleportStrings.Trans("TeleportMaturityExceeded"), ImDialog.IM_NOTHING_SPECIAL, session_id);
                    SendSimpleIm(from_id, "", ImDialog.IM_LURE_DECLINED, session_id);
                }
                else if (doesUserRequireMaturityIncrease)
                {
                    ClientNotifications.Add("TeleportOffered_MaturityExceeded", args, payload, MatureLureCallback, names);
                }
                else
                {
                    string notification;
                    Action<JsonValue, NotificationResponse> functor;
                    if (dialog == ImDialog.IM_LURE_USER)
                    {
                        notification = "TeleportOffered";
                        functor = LureCallback;
                    }
                    else
                    {
                        notification = "TeleportRequest";
                        functor = TeleportRequestCallback;
                    }

                    // [RLVa:KB] - Checked: RLVa-1.4.9
                    if (fRlvAutoAccept)
                    {
                        if (dialog == ImDialog.IM_LURE_USER)
                            RlvTeleport.SetCanCancelTp(false);
                        if (is_do_not_disturb)
                            SendDoNotDisturbMessage(from_id, cf);
                        ClientNotifications.ForceResponse(payload, 0, functor);
                    }
                    else
                    {
                        ClientNotifications.Add(notification, args, payload, functor, names);

                        // <FS:PP> Flash application icon after receiving a teleport request
                        if (dialog == ImDialog.IM_TELEPORT_REQUEST && gSnapshot.SettingBool("FSFlashOnMessage"))
                        {
                            TeleportService.Op("flash_icon", JsonValue.Object().Set("seconds", 5.0));
                        }
                        // </FS:PP>
                    }
                    // [/RLVa:KB]
                }
            }
        }

        // llimprocessing.cpp teleport_region_info_cb() <FS:Ansariel> FIRE-6786: Always show teleport location in
        // teleport offer. Runs when the library answers slurl_from_pos_global ({"op":"slurl","token","slurl"}).
        public void OnSlurl(long token, string slurl)
        {
            if (!mSlurlWaits.TryGetValue(token, out SlurlWait w)) return;
            mSlurlWaits.Remove(token);
            JsonValue args = w.Args;

            if (RlvTeleport.HasBehaviour("showloc"))
            {
                args.Set("POS_SLURL", TeleportStrings.Rlv(RlvTeleport.HiddenGeneric));
            }
            else
            {
                args.Set("POS_SLURL", slurl);
            }

            string name;
            Action<JsonValue, NotificationResponse> functor = null;
            if (!w.CanUserAccessDstRegion)
            {
                name = "TeleportOffered_MaturityBlocked_SLUrl";
                SendSimpleIm(w.FromId, TeleportStrings.Trans("TeleportMaturityExceeded"), ImDialog.IM_NOTHING_SPECIAL, w.SessionId);
                SendSimpleIm(w.FromId, "", ImDialog.IM_LURE_DECLINED, w.SessionId);
            }
            else if (w.DoesUserRequireMaturityIncrease)
            {
                // verbatim: Firestorm registers no functor for this name, so its buttons run nothing
                name = "TeleportOffered_MaturityExceeded_SLUrl";
            }
            else
            {
                name = "TeleportOffered_SLUrl";
                functor = LureCallback;     // params.functor.name = "TeleportOffered"
            }

            ClientNotifications.Add(name, args, w.Payload, functor, w.Names);

            if (gSnapshot.SettingBool("FSFlashOnMessage"))
            {
                TeleportService.Op("flash_icon", JsonValue.Object().Set("seconds", 5.0));
            }
        }

        // llimprocessing.cpp LLIMProcessing::processNewMessage(), case IM_GODLIKE_LURE_USER
        private void ProcessGodlikeLure(LLUUID from_id, LLUUID session_id, string name, string message, byte[] binary_bucket)
        {
            int region_access = SimAccess.MIN;
            string region_info = JsonValue.BytesToString(binary_bucket);
            string region_access_str = "";
            string region_access_icn = "";
            string region_access_lc = "";

            bool canUserAccessDstRegion = true;
            bool doesUserRequireMaturityIncrease = false;

            if (ParseLureBucket(region_info, out _, out _, out _, out region_access))
            {
                region_access_str = TeleportStrings.AccessToString(region_access);
                region_access_icn = TeleportStrings.AccessIcon(region_access);
                region_access_lc = region_access_str.ToLowerInvariant();

                MaturityChecks(region_access, ref canUserAccessDstRegion, ref doesUserRequireMaturityIncrease);
            }

            JsonValue args = JsonValue.Object()
                .Set("NAME_SLURL", "secondlife:///app/agent/" + from_id + "/about")
                .Set("MESSAGE", message)
                .Set("MATURITY_STR", region_access_str)
                .Set("MATURITY_ICON", region_access_icn)
                .Set("REGION_CONTENT_MATURITY", region_access_lc);
            JsonValue payload = JsonValue.Object()
                .Set("from_id", from_id)
                .Set("lure_id", session_id)
                .Set("godlike", true)
                .Set("region_maturity", region_access);
            var names = new Dictionary<LLUUID, string> { { from_id, name } };

            if (!canUserAccessDstRegion)
            {
                ClientNotifications.Add("TeleportOffered_MaturityBlocked", args, payload, null, names);
                SendSimpleIm(from_id, TeleportStrings.Trans("TeleportMaturityExceeded"), ImDialog.IM_NOTHING_SPECIAL, session_id);
                SendSimpleIm(from_id, "", ImDialog.IM_LURE_DECLINED, session_id);
            }
            else if (doesUserRequireMaturityIncrease)
            {
                ClientNotifications.Add("TeleportOffered_MaturityExceeded", args, payload, MatureLureCallback, names);
            }
            else
            {
                // do not show a message box, because you're about to be
                // teleported.
                ClientNotifications.ForceResponse(payload, 0, LureCallback);
            }
        }

        // llviewermessage.cpp lure_callback() (functor "TeleportOffered")
        private void LureCallback(JsonValue payload, NotificationResponse response)
        {
            int option = response.Option;

            LLUUID from_id = payload["from_id"].AsUUID();
            LLUUID lure_id = payload["lure_id"].AsUUID();
            bool godlike = payload["godlike"].AsBool();

            switch (option)
            {
                case 0:
                    // accept
                    gAgent.TeleportViaLure(lure_id, godlike);
                    break;
                default:
                    // decline
                    SendSimpleIm(from_id, "", ImDialog.IM_LURE_DECLINED, lure_id);
                    break;
            }
            // <FS:Ansariel> [FS communication UI] FIRE-11536: Commenting out CHUI-112 (no repost of the form)
            TeleportService.PublishStatus();
        }

        // llviewermessage.cpp mature_lure_callback() (functor "TeleportOffered_MaturityExceeded")
        private void MatureLureCallback(JsonValue payload, NotificationResponse response)
        {
            int option = response.Option;

            LLUUID from_id = payload["from_id"].AsUUID();
            LLUUID lure_id = payload["lure_id"].AsUUID();
            bool godlike = payload["godlike"].AsBool();
            int region_access = payload["region_maturity"].AsInt() & 0xFF;

            switch (option)
            {
                case 0:
                    // accept
                    TeleportService.Op("set_setting", JsonValue.Object()
                        .Set("name", "PreferredMaturity").Set("value", region_access).Set("type", "U32"));
                    gAgent.SetMaturityRatingChangeDuringTeleport(region_access);
                    gAgent.TeleportViaLure(lure_id, godlike);
                    break;
                default:
                    // decline
                    SendSimpleIm(from_id, "", ImDialog.IM_LURE_DECLINED, lure_id);
                    break;
            }
            TeleportService.PublishStatus();
        }

        // llviewermessage.cpp teleport_request_callback() (functor "TeleportRequest")
        private void TeleportRequestCallback(JsonValue payload, NotificationResponse response)
        {
            LLUUID from_id = payload["from_id"].AsUUID();
            if (from_id.isNull())
            {
                TeleportService.Log("WARNING", "from_id is NULL");
                return;
            }

            // if (LLMuteList::getInstance()->isMuted(from_id) && !LLMuteList::isLinden(av_name.getUserName())) return;
            // the library's mute list: it checks again when it runs send_lures ("check_mute": true)
            int option = response.Option;
            switch (option)
            {
                // Yes
                case 0:
                {
                    // send_lures(dummy_notification {"payload":{"ids":[from_id]}}, dummy_response {"message"})
                    TeleportService.Op("send_lures", JsonValue.Object()
                        .Set("ids", JsonValue.Array().Add(JsonValue.String(from_id.ToString())))
                        .Set("message", response.Text ?? "")
                        .Set("check_mute", true));
                    break;
                }
                // No
                default:
                    break;
            }
        }

        // llimprocessing.cpp LLIMProcessing::getAutoresponseTextForAvatar() <FS> FS autoresponse feature
        // The contact sets' overrides (LGGContactSets::getAutoresponseForFriend) are the library's: it sends them in
        // "cf" ("autoresponse_busy", "autoresponse_nonfriends", "autoresponse") when the sender has one.
        private string GetAutoresponseTextForAvatar(LLUUID from_id, bool is_do_not_disturb, bool is_autorespond,
            bool is_autorespond_nonfriends, bool is_afk, bool send_away_response, bool is_friend, JsonValue cf)
        {
            string response = "";
            if (is_do_not_disturb)
            {
                response = cf.Has("autoresponse_busy")
                    ? cf["autoresponse_busy"].AsString()
                    : gSnapshot.SettingString("DoNotDisturbModeResponse");
            }
            else if (is_autorespond_nonfriends && !is_friend)
            {
                response = cf.Has("autoresponse_nonfriends")
                    ? cf["autoresponse_nonfriends"].AsString()
                    : gSnapshot.SettingString("FSAutorespondNonFriendsResponse");
            }
            else if (is_autorespond)
            {
                response = cf.Has("autoresponse")
                    ? cf["autoresponse"].AsString()
                    : gSnapshot.SettingString("FSAutorespondModeResponse");
            }
            else if (is_afk && send_away_response)
            {
                response = gSnapshot.SettingString("FSAwayAvatarResponse");
            }
            else
            {
                TeleportService.Log("WARNING", "Unknown auto-response mode");
            }
            return response;
        }

        // llviewermessage.cpp send_do_not_disturb_message(msg, from_id, session_id = null)
        private void SendDoNotDisturbMessage(LLUUID from_id, JsonValue cf)
        {
            if (gSnapshot.DoNotDisturb || cf["is_do_not_disturb"].AsBool())
            {
                // <FS> FS autoresponse feature: getAutoresponseTextForAvatar(from_id, true, false, false, false, false, false)
                string response = GetAutoresponseTextForAvatar(from_id, true, false, false, false, false, false, cf);
                TeleportService.ImReply(from_id, response, ImDialog.IM_DO_NOT_DISTURB_AUTO_RESPONSE, LLUUID.Null);
            }
        }

        // llviewermessage.cpp send_rejecting_tp_offers_message() <FS:PP> FIRE-1245
        private void SendRejectingTpOffersMessage(LLUUID from_id)
        {
            string response = gSnapshot.SettingString("FSRejectTeleportOffersResponse");
            TeleportService.ImReply(from_id, response, ImDialog.IM_DO_NOT_DISTURB_AUTO_RESPONSE, LLUUID.Null);
        }

        // llviewermessage.cpp send_simple_im(to_id, message, dialog, id)
        private static void SendSimpleIm(LLUUID to_id, string message, int dialog, LLUUID id)
        {
            TeleportService.ImReply(to_id, message, dialog, id);
        }
    }
}
