/**
 * @file cf_money_messages.cpp
 * @brief The L$ functions from newview/llviewermessage.cpp: give_money() (MoneyTransferRequest, used by the pay
 *        window, LLFloaterPay) and the balance reply (process_money_balance_reply: the status bar's balance, the
 *        "you paid" / "paid you" notifications or chat lines).
 *
 * libcrystalfrost port: bodies are copied verbatim from Firestorm's llviewermessage.cpp; removed code is marked
 * CF-CUT, gaps CF-PORT-NEXT. They are declared in seams/llviewermessage.h and registered in client/cf_session.cpp
 * in llstartup.cpp register_viewer_callbacks()'s place.
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */
#include "llviewerprecompiledheaders.h"
#include "llviewermessage.h"

#include "llagent.h"
#include "llavatarnamecache.h"
#include "llcachename.h"
#include "llchat.h"
#include "llmutelist.h"
#include "llnotificationmanager.h"
#include "llnotificationsutil.h"
#include "llslurl.h"
#include "llstatusbar.h"
#include "lltransactionflags.h"
#include "lltransactiontypes.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewerregion.h"
#include "message.h"
#include "rlvactions.h"

#include <deque>

static void process_money_balance_reply_extended(LLMessageSystem* msg);

// llviewermessage.cpp, verbatim but for the buy-currency floater
void give_money(const LLUUID& uuid, LLViewerRegion* region, S32 amount, bool is_group,
                S32 trx_type, const std::string& desc)
{
    if(0 == amount || !region) return;
    amount = abs(amount);
    LL_INFOS("Messaging") << "give_money(" << uuid << "," << amount << ")"<< LL_ENDL;
    if(can_afford_transaction(amount))
    {
        if (uuid.isNull())
        {
            LL_WARNS() << "Failed to send L$ gift to to Null UUID." << LL_ENDL;
            return;
        }
//      gStatusBar->debitBalance(amount);
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_MoneyTransferRequest);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        msg->nextBlockFast(_PREHASH_MoneyData);
        msg->addUUIDFast(_PREHASH_SourceID, gAgent.getID() );
        msg->addUUIDFast(_PREHASH_DestID, uuid);
        msg->addU8Fast(_PREHASH_Flags, pack_transaction_flags(false, is_group));
        msg->addS32Fast(_PREHASH_Amount, amount);
        msg->addU8Fast(_PREHASH_AggregatePermNextOwner, (U8)LLAggregatePermissions::AP_EMPTY);
        msg->addU8Fast(_PREHASH_AggregatePermInventory, (U8)LLAggregatePermissions::AP_EMPTY);
        msg->addS32Fast(_PREHASH_TransactionType, trx_type );
        msg->addStringFast(_PREHASH_Description, desc);
        msg->sendReliable(region->getHost());
    }
    else
    {
        LLStringUtil::format_map_t args;
        args["AMOUNT"] = llformat("%d", amount);
        // CF-PORT-NEXT(BUY-CURRENCY): LLBuyCurrencyHTML::openCurrencyFloater( LLTrans::getString("giving", args), amount );
        // (the buy L$ floater is a web page in Firestorm's internal browser, which is not ported)
        LL_WARNS("Messaging") << "give_money: balance too low for L$" << amount << " (the buy L$ window is not ported)" << LL_ENDL;
    }
}

// llviewermessage.cpp, verbatim but for the opensim currency wrapper and the tip tracker
void process_money_balance_reply( LLMessageSystem* msg, void** )
{
    S32 balance = 0;
    S32 credit = 0;
    S32 committed = 0;
    std::string desc;
    LLUUID tid;

    msg->getUUID("MoneyData", "TransactionID", tid);
    msg->getS32("MoneyData", "MoneyBalance", balance);
    msg->getS32("MoneyData", "SquareMetersCredit", credit);
    msg->getS32("MoneyData", "SquareMetersCommitted", committed);
    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_Description, desc);
// <FS:AW opensim currency support>
//  LL_INFOS("Messaging") << "L$, credit, committed: " << balance << " " << credit << " "
    // libcrystalfrost: Tea::wrapCurrency (OpenSim currency names) is OpenSim support, not built
    LL_INFOS("Messaging") << "L$, credit, committed: " << balance << " " << credit << " "
// <FS:AW opensim currency support>
            << committed << LL_ENDL;


    if (gStatusBar)
    {
        gStatusBar->setBalance(balance);
        gStatusBar->setLandCredit(credit);
        gStatusBar->setLandCommitted(committed);
    }

    if (desc.empty()
        || !gSavedSettings.getBOOL("NotifyMoneyChange"))
    {
        // ...nothing to display
        return;
    }

    // Suppress duplicate messages about the same transaction
    static std::deque<LLUUID> recent;
    if (std::find(recent.rbegin(), recent.rend(), tid) != recent.rend())
    {
        return;
    }

    // Once the 'recent' container gets large enough, chop some
    // off the beginning.
    const U32 MAX_LOOKBACK = 30;
    const S32 POP_FRONT_SIZE = 12;
    if(recent.size() > MAX_LOOKBACK)
    {
        LL_DEBUGS("Messaging") << "Removing oldest transaction records" << LL_ENDL;
        recent.erase(recent.begin(), recent.begin() + POP_FRONT_SIZE);
    }
    //LL_DEBUGS("Messaging") << "Pushing back transaction " << tid << LL_ENDL;
    recent.push_back(tid);

    if (msg->has("TransactionInfo"))
    {
        // ...message has extended info for localization
        process_money_balance_reply_extended(msg);
    }
    else
    {
        // Only old dev grids will not supply the TransactionInfo block,
        // so we can just use the hard-coded English string.
        LLSD args;
        args["MESSAGE"] = desc;
        LLNotificationsUtil::add("SystemMessage", args);
    }
}

static std::string reason_from_transaction_type(S32 transaction_type,
                                                const std::string& item_desc)
{
    // *NOTE: The keys for the reason strings are unusual because
    // an earlier version of the code used English language strings
    // extracted from hard-coded server English descriptions.
    // Keeping them so we don't have to re-localize them.
    switch (transaction_type)
    {
        case TRANS_OBJECT_SALE:
        {
            LLStringUtil::format_map_t arg;
            arg["ITEM"] = item_desc;
            return LLTrans::getString("for item", arg);
        }
        case TRANS_LAND_SALE:
            return LLTrans::getString("for a parcel of land");

        case TRANS_LAND_PASS_SALE:
            return LLTrans::getString("for a land access pass");

        case TRANS_GROUP_LAND_DEED:
            return LLTrans::getString("for deeding land");

        case TRANS_GROUP_CREATE:
            return LLTrans::getString("to create a group");

        case TRANS_GROUP_JOIN:
            return LLTrans::getString("to join a group");

        case TRANS_UPLOAD_CHARGE:
            return LLTrans::getString("to upload");

        case TRANS_CLASSIFIED_CHARGE:
            return LLTrans::getString("to publish a classified ad");

        case TRANS_GIFT:
            // Simulator returns "Payment" if no custom description has been entered
            return (item_desc == "Payment" ? std::string() : item_desc);

        // These have no reason to display, but are expected and should not
        // generate warnings
        case TRANS_PAY_OBJECT:
        case TRANS_OBJECT_PAYS:
            return std::string();

        default:
            LL_WARNS() << "Unknown transaction type "
                << transaction_type << LL_ENDL;
            return std::string();
    }
}

static void money_balance_group_notify(const LLUUID& group_id,
                                       const std::string& name,
                                       bool is_group,
                                       std::string notification,
                                       LLSD args,
                                       LLSD payload)
{
    static LLCachedControl<bool> balance_change_in_chat(gSavedSettings, "FSPaymentInfoInChat");

    if (balance_change_in_chat)
    {
        LLChat chat;
        chat.mText = args["SLURLMESSAGE"].asString();
        chat.mSourceType = CHAT_SOURCE_SYSTEM;
        LLSD chat_args;
        chat_args["money_tracker"] = true;
        chat_args["console_message"] = llformat(args["MESSAGE"].asString().c_str(), name.c_str());
        LLNotificationsUI::LLNotificationManager::instance().onChat(chat, chat_args);
    }
    else
    {
        // Message uses name SLURLs, don't actually have to substitute in
        // the name.  We're just making sure it's available.
        // Notification is either PaymentReceived or PaymentSent
        LLNotificationsUtil::add(notification, args, payload);
    }
}

static void money_balance_avatar_notify(const LLUUID& agent_id,
                                        const LLAvatarName& av_name,
                                        std::string notification,
                                        LLSD args,
                                        LLSD payload)
{
    static LLCachedControl<bool> balance_change_in_chat(gSavedSettings, "FSPaymentInfoInChat");

    if (balance_change_in_chat)
    {
        LLChat chat;
        chat.mText = args["SLURLMESSAGE"].asString();
        chat.mSourceType = CHAT_SOURCE_SYSTEM;
        LLSD chat_args;
        chat_args["money_tracker"] = true;
        chat_args["console_message"] = llformat(args["MESSAGE"].asString().c_str(), av_name.getCompleteName().c_str());
        LLNotificationsUI::LLNotificationManager::instance().onChat(chat, chat_args);
    }
    else
    {
        // Message uses name SLURLs, don't actually have to substitute in
        // the name.  We're just making sure it's available.
        // Notification is either PaymentReceived or PaymentSent
        LLNotificationsUtil::add(notification, args, payload);
    }
}

static void process_money_balance_reply_extended(LLMessageSystem* msg)
{
    // Added in server 1.40 and viewer 2.1, support for localization
    // and agent ids for name lookup.
    S32 transaction_type = 0;
    LLUUID source_id;
    bool is_source_group = false;
    LLUUID dest_id;
    bool is_dest_group = false;
    S32 amount = 0;
    std::string item_description;
    bool success = false;
    // <FS:Ansariel> If we output to chat history and probably console,
    //               don't create an SLURL for the name or we will end
    //               up with a SLURL in the console
    static LLCachedControl<bool> balance_change_in_chat(gSavedSettings, "FSPaymentInfoInChat");

    msg->getS32("TransactionInfo", "TransactionType", transaction_type);
    msg->getUUID("TransactionInfo", "SourceID", source_id);
    msg->getBOOL("TransactionInfo", "IsSourceGroup", is_source_group);
    msg->getUUID("TransactionInfo", "DestID", dest_id);
    msg->getBOOL("TransactionInfo", "IsDestGroup", is_dest_group);
    msg->getS32("TransactionInfo", "Amount", amount);
    msg->getString("TransactionInfo", "ItemDescription", item_description);
    msg->getBOOL("MoneyData", "TransactionSuccess", success);
    LL_INFOS("Money") << "MoneyBalanceReply source " << source_id
        << " dest " << dest_id
        << " type " << transaction_type
        << " item " << item_description << LL_ENDL;

    if (source_id.isNull() && dest_id.isNull())
    {
        // this is a pure balance update, no notification required
        return;
    }

    std::string source_slurl;
    std::string source_slurl_name;
    if (is_source_group)
    {
        source_slurl =
            LLSLURL( "group", source_id, "inspect").getSLURLString();
        source_slurl_name = source_slurl;
    }
    else
    {
        source_slurl_name =LLSLURL( "agent", source_id, "completename").getSLURLString();
        source_slurl =LLSLURL( "agent", source_id, "inspect").getSLURLString();
    }

    std::string dest_slurl;
    std::string dest_slurl_name;
    if (is_dest_group)
    {
        dest_slurl =
            LLSLURL( "group", dest_id, "inspect").getSLURLString();
        dest_slurl_name = dest_slurl;
    }
    else
    {
        dest_slurl_name = LLSLURL( "agent", dest_id, "completename").getSLURLString();
        dest_slurl = LLSLURL( "agent", dest_id, "inspect").getSLURLString();
    }

    std::string reason =
        reason_from_transaction_type(transaction_type, item_description);

    LLStringUtil::format_map_t args;
    args["REASON"] = reason; // could be empty
    args["AMOUNT"] = llformat("%d", amount);

    // Need to delay until name looked up, so need to know whether or not
    // is group
    bool is_name_group = false;
    LLUUID name_id;
    std::string message;
    std::string message_notification_well;
    std::string notification;
    LLSD final_args;
    LLSD payload;

    bool you_paid_someone = (source_id == gAgentID);
    std::string gift_suffix = (transaction_type == TRANS_GIFT ? "_gift" : "");
    if (you_paid_someone)
    {
        if(!gSavedSettings.getBOOL("NotifyMoneySpend"))
        {
            return;
        }
        args["NAME"] = balance_change_in_chat ? "%s" : dest_slurl;
        is_name_group = is_dest_group;
        name_id = dest_id;
        if (!reason.empty())
        {
            if (dest_id.notNull())
            {
                message = success ? LLTrans::getString("you_paid_ldollars" + gift_suffix, args) :
                                    LLTrans::getString("you_paid_failure_ldollars" + gift_suffix, args);
            }
            else
            {
                // transaction fee to the system, eg, to create a group
                message = success ? LLTrans::getString("you_paid_ldollars_no_name", args) :
                                    LLTrans::getString("you_paid_failure_ldollars_no_name", args);
            }
        }
        else
        {
            if (dest_id.notNull())
            {
                message = success ? LLTrans::getString("you_paid_ldollars_no_reason", args) :
                                    LLTrans::getString("you_paid_failure_ldollars_no_reason", args);
            }
            else
            {
                // no target, no reason, you just paid money
                message = success ? LLTrans::getString("you_paid_ldollars_no_info", args) :
                                    LLTrans::getString("you_paid_failure_ldollars_no_info", args);
            }
        }

        final_args["MESSAGE"] = message;
        payload["dest_id"] = dest_id;
        notification = success ? "PaymentSent" : "PaymentFailure";

        // <FS:AO> Additionally, always add a SLURL-enabled form.
        is_name_group = is_dest_group;
        name_id = dest_id;

        args["NAME"] = dest_slurl;
        if (!reason.empty())
        {
            if (dest_id.notNull())
            {
                message = success ? LLTrans::getString("you_paid_ldollars" + gift_suffix, args) :
                                    LLTrans::getString("you_paid_failure_ldollars" + gift_suffix, args);
            }
            else
            {
                // transaction fee to the system, eg, to create a group
                message = success ? LLTrans::getString("you_paid_ldollars_no_name", args) :
                                    LLTrans::getString("you_paid_failure_ldollars_no_name", args);
            }
        }
        else
        {
            if (dest_id.notNull())
            {
                message = success ? LLTrans::getString("you_paid_ldollars_no_reason", args) :
                                    LLTrans::getString("you_paid_failure_ldollars_no_reason", args);
            }
            else
            {
                // no target, no reason, you just paid money
                message = success ? LLTrans::getString("you_paid_ldollars_no_info", args) :
                                    LLTrans::getString("you_paid_failure_ldollars_no_info", args);
            }
        }
        final_args["SLURLMESSAGE"] = message;
        payload["dest_id"] = dest_id;

        args["NAME"] = dest_slurl_name;
        if (!reason.empty())
        {
            if (dest_id.notNull())
            {
                message_notification_well = success ? LLTrans::getString("you_paid_ldollars" + gift_suffix, args) :
                                                      LLTrans::getString("you_paid_failure_ldollars" + gift_suffix, args);
            }
            else
            {
                // transaction fee to the system, eg, to create a group
                message_notification_well = success ? LLTrans::getString("you_paid_ldollars_no_name", args) :
                                                      LLTrans::getString("you_paid_failure_ldollars_no_name", args);
            }
        }
        else
        {
            if (dest_id.notNull())
            {
                message_notification_well = success ? LLTrans::getString("you_paid_ldollars_no_reason", args) :
                                                      LLTrans::getString("you_paid_failure_ldollars_no_reason", args);
            }
            else
            {
                // no target, no reason, you just paid money
                message_notification_well = success ? LLTrans::getString("you_paid_ldollars_no_info", args) :
                                                      LLTrans::getString("you_paid_failure_ldollars_no_info", args);
            }
        }
    }
    else
    {
        // ...someone paid you
        if(!gSavedSettings.getBOOL("NotifyMoneyReceived"))
        {
            return;
        }
        args["NAME"] = balance_change_in_chat ? "%s" : source_slurl;
        is_name_group = is_source_group;
        name_id = source_id;

        // <FS:Ansariel> FIRE-21803: Prevent cheating IM restriction via pay message
        //if (!reason.empty() && !LLMuteList::getInstance()->isMuted(source_id))
        bool is_muted = LLMuteList::getInstance()->isMuted(source_id);
        if (!reason.empty() && !is_muted && RlvActions::canReceiveIM(source_id))
        // </FS:Ansariel>
        {
            message = LLTrans::getString("paid_you_ldollars" + gift_suffix, args);
        }
        else
        {
            message = LLTrans::getString("paid_you_ldollars_no_reason", args);
        }
        final_args["MESSAGE"] = message;

        // make notification loggable
        payload["from_id"] = source_id;
        notification = "PaymentReceived";

        // <FS:AO> Additionally, always add a SLURL-enabled form.
        is_name_group = is_source_group;
        name_id = source_id;

        args["NAME"] = source_slurl;
        if (!reason.empty() && !is_muted && RlvActions::canReceiveIM(source_id))
        {
            message = LLTrans::getString("paid_you_ldollars" + gift_suffix, args);
        }
        else
        {
            message = LLTrans::getString("paid_you_ldollars_no_reason", args);
        }
        final_args["SLURLMESSAGE"] = message;

        args["NAME"] = source_slurl_name;
        if (!reason.empty() && !is_muted && RlvActions::canReceiveIM(source_id))
        {
            message_notification_well = LLTrans::getString("paid_you_ldollars" + gift_suffix, args);
        }
        else
        {
            message_notification_well = LLTrans::getString("paid_you_ldollars_no_reason", args);
        }
        // </FS:AO>
    }

    payload["payment_is_group"] = is_name_group;
    payload["payment_message"] = message_notification_well;

    // <FS:Ansariel> TipTracker Support
    // CF-PORT-NEXT(MONEY-TRACKER): the tip tracker floater (FSMoneyTracker, "money_tracker", FSAlwaysTrackPayments)
    // FSMoneyTracker* tipTracker = LLFloaterReg::getTypedInstance<FSMoneyTracker>("money_tracker");
    // if (success && ((tipTracker->isShown() || tipTracker->isMinimized()) || gSavedSettings.getBOOL("FSAlwaysTrackPayments")))
    // {
    //     tipTracker->addPayment(name_id, is_name_group, amount, !you_paid_someone);
    // }
    // // </FS:Ansariel>>

    // Despite using SLURLs, wait until the name is available before
    // showing the notification, otherwise the UI layout is strange and
    // the user sees a "Loading..." message
    if (is_name_group)
    {
        gCacheName->getGroup(name_id,
                        boost::bind(&money_balance_group_notify,
                                    _1, _2, _3,
                                    notification, final_args, payload));
    }
    else
    {
        LLAvatarNameCache::get(name_id, boost::bind(&money_balance_avatar_notify, _1, _2, notification, final_args, payload));
    }
}
