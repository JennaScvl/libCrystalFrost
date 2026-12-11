/**
 * @file llfloaterpay.cpp
 * @author Aaron Brashears, Kelly Washington, James Cook
 * @brief Implementation of the LLFloaterPay class.
 *
 * libcrystalfrost port: Firestorm's LLFloaterPay, verbatim but for the widgets. The floater is not built by llui:
 * each widget it reads or sets is a member holding that widget's value (the amount field's text, the quick pay
 * buttons' labels and visibility, the Pay button's state ...), and the renderer builds its own window from them
 * (UI model channel "pay", protocol in port/cf_profile_model.h). The renderer's input reaches the same callbacks
 * Firestorm's widgets call (onKeystroke, onGive, onCancel). Drawing and layout (the quick pay buttons' widths,
 * the floater reshape) are CF-CUT(UI); the renderer lays out its window.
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

#include "llfloaterpay.h"

#include "message.h"
#include "lllslconstants.h"     // MAX_PAY_BUTTONS
#include "lluuid.h"

#include "llagent.h"
#include "llavatarnamecache.h"  // libcrystalfrost: the payee's name for the renderer
#include "llcachename.h"        // libcrystalfrost: the payee group's name for the renderer
#include "llresmgr.h"
#include "llmutelist.h"
#include "llnotificationsutil.h"
#include "llfloaterreporter.h"     // OBJECT_PAY_REQUEST
#include "llslurl.h"
#include "llstatusbar.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llselectmgr.h"
#include "lltransactiontypes.h"
#include "llviewermessage.h"    // libcrystalfrost: give_money() (the test op)

#include "llviewercontrol.h"

#include "cf_chat_model.h"      // libcrystalfrost: floaterString()
#include "cf_ui_model.h"        // libcrystalfrost: the renderer's pay window

#include "rlvactions.h"

#include <map>
#include <memory>

///----------------------------------------------------------------------------
/// Local function declarations, constants, enums, and typedefs
///----------------------------------------------------------------------------

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// Class LLGiveMoneyInfo
//
// A small class used to track callback information
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
class LLFloaterPay;

struct LLGiveMoneyInfo
{
    LLFloaterPay* mFloater;
    S32 mAmount;
    LLGiveMoneyInfo(LLFloaterPay* floater, S32 amount) :
        mFloater(floater), mAmount(amount){}
};

typedef std::shared_ptr<LLGiveMoneyInfo> give_money_ptr;

namespace
{
    const std::string PAY_CHANNEL = "pay";
}

///----------------------------------------------------------------------------
/// Class LLFloaterPay
///----------------------------------------------------------------------------

// libcrystalfrost: not an LLFloater (the window is the renderer's); the floater's name and key as LLFloaterReg gave them
class LLFloaterPay
{
public:
    LLFloaterPay(const std::string& name, const LLSD& key);
    virtual ~LLFloaterPay();
    /*virtual*/ bool    postBuild();
    /*virtual*/ void onClose(bool app_quitting);

    void setCallback(money_callback callback) { mCallback = callback; }


    static void payViaObject(money_callback callback, LLSafeHandle<LLObjectSelection> selection);

    static void payDirectly(money_callback callback,
                            const LLUUID& target_id,
                            bool is_group);
    static bool payConfirmationCallback(const LLSD& notification,
                                        const LLSD& response,
                                        give_money_ptr info);

    // libcrystalfrost: LLFloaterReg::showTypedInstance / findInstance for "pay_resident" / "pay_object"
    static LLFloaterPay* showTypedInstance(const std::string& name, const LLSD& key);
    static LLFloaterPay* findInstance(const std::string& name, const LLSD& key);
    // libcrystalfrost: LLFloater::closeFloater(): onClose, the renderer's window closes, the floater is destroyed after
    // the frame (callbacks may still be on the stack)
    void closeFloater(bool app_quitting = false);
    // libcrystalfrost: the renderer's input ({"op":"model","channel":"pay",...})
    void onAction(const LLSD& in);
    // libcrystalfrost: the window's state for the renderer
    LLSD getState() const;
    void changed() { mChanged = true; }
    static void flush();
    static void destroyAll();

private:
    static void onCancel(void* data);
    static void onKeystroke(void* data);     // libcrystalfrost: was (LLLineEditor* editor, void* data)
    static void onGive(give_money_ptr info);
    void give(S32 amount);
    static void processPayPriceReply(LLMessageSystem* msg, void **userdata);
    void finishPayUI(const LLUUID& target_id, bool is_group);
    void setTitle(const std::string& title) { mTitle = title; changed(); }
    std::string getString(const std::string& name) const;
    void resolvePayeeName();    // libcrystalfrost: the payee_name text box shows the SLURL's name; the renderer gets it

protected:
    std::vector<give_money_ptr> mCallbackData;
    money_callback mCallback;
    std::string mObjectNameText;        // libcrystalfrost: "object_name_text" (was LLTextBox*)
    LLUUID mTargetUUID;
    bool mTargetIsGroup;
    bool mHaveName;

    // libcrystalfrost: a quick pay button's label and visibility (was LLButton*)
    struct QuickPayButton
    {
        std::string mLabel;
        bool        mVisible = false;
    };
    QuickPayButton mQuickPayButton[MAX_PAY_BUTTONS];
    give_money_ptr mQuickPayInfo[MAX_PAY_BUTTONS];

    LLSafeHandle<LLObjectSelection> mObjectSelection;

    // <FS:Ansariel> FIRE-16812: Remember last amount paid
    static S32 sLastAmount;

    // libcrystalfrost: the floater's identity and the rest of its widgets' values
    std::string mName;                  // "pay_resident" | "pay_object"
    LLSD        mKey;                   // the target (LLFloaterReg key)
    std::string mTitle;
    std::string mPayeeName;             // "payee_name": the payee's SLURL
    LLUUID      mPayeeId;
    std::string mPayeeDisplayName;      // the SLURL's name, resolved for the renderer
    std::string mAmount;                // "amount"
    bool        mAmountVisible = false;
    bool        mAmountTextVisible = false;
    bool        mPayVisible = false;
    bool        mPayEnabled = false;
    bool        mMessageEnabled = true; // "payment_message"
    std::string mPaymentMessage;
    bool        mFocusAmount = false;   // "Make sure the amount field has focus" (once)
    bool        mWaitingForPrices = false;  // libcrystalfrost: RequestPayPrice sent, PayPriceReply not yet in
    bool        mChanged = true;
    bool        mOpened = false;        // the renderer got "open"
    bool        mDead = false;
    boost::signals2::connection mNameConnection;

    typedef std::map<std::string, std::unique_ptr<LLFloaterPay>> instance_map_t;
    static instance_map_t sInstances;
    static std::string instanceKey(const std::string& name, const LLSD& key) { return name + "|" + key.asString(); }
public:
    const std::string& getInstanceKey() const { return mInstanceKey; }
private:
    std::string mInstanceKey;
};

// <FS:Ansariel> FIRE-16812: Remember last amount paid
S32 LLFloaterPay::sLastAmount = 0;
const S32 FASTPAY_BUTTON_WIDTH = 80;
// <FS:Ansariel> FIRE-16092: Make payment confirmation customizable
//const S32 PAY_AMOUNT_NOTIFICATION = 200;

LLFloaterPay::instance_map_t LLFloaterPay::sInstances;

LLFloaterPay::LLFloaterPay(const std::string& name, const LLSD& key)
    : mCallbackData(),
      mCallback(nullptr),
      mObjectNameText(),
      mTargetUUID(key.asUUID()),
      mTargetIsGroup(false),
      mHaveName(false),
      mName(name),
      mKey(key),
      mInstanceKey(instanceKey(name, key))
{
}

// Destroys the object
LLFloaterPay::~LLFloaterPay()
{
    std::vector<give_money_ptr>::iterator iter;
    for (iter = mCallbackData.begin(); iter != mCallbackData.end(); ++iter)
    {
        (*iter)->mFloater = NULL;
    }
    mCallbackData.clear();
    // Name callbacks will be automatically disconnected since LLFloater is trackable
    mNameConnection.disconnect();   // libcrystalfrost: not an LLFloater (trackable): disconnected here

    // In case this floater is currently waiting for a reply.
    // libcrystalfrost: only if the handler is this floater's (another pay window may be waiting now)
    if (gMessageSystem && mWaitingForPrices)
    {
        gMessageSystem->setHandlerFuncFast(_PREHASH_PayPriceReply, 0, 0);
    }
}

std::string LLFloaterPay::getString(const std::string& name) const
{
    // libcrystalfrost: LLFloater::getString() reads the floater's XUI <string>s
    std::string value = cf::chat::floaterString(mName == "pay_object" ? "floater_pay_object.xml" : "floater_pay.xml", name);
    LLStringUtil::trim(value);
    return value;
}

bool LLFloaterPay::postBuild()
{
    S32 i = 0;

    give_money_ptr info = std::make_shared<LLGiveMoneyInfo>(this, PAY_BUTTON_DEFAULT_0);
    mCallbackData.push_back(info);

    // libcrystalfrost: childSetAction("fastpay 1", boost::bind(LLFloaterPay::onGive, info)) -> onAction "give" button 0
    // getChildView("fastpay 1")->setVisible(false);
    mQuickPayButton[i].mLabel = llformat("L$%d", PAY_BUTTON_DEFAULT_0);   // the XUI label
    mQuickPayButton[i].mVisible = false;
    mQuickPayInfo[i] = info;
    ++i;

    info = std::make_shared<LLGiveMoneyInfo>(this, PAY_BUTTON_DEFAULT_1);
    mCallbackData.push_back(info);

    mQuickPayButton[i].mLabel = llformat("L$%d", PAY_BUTTON_DEFAULT_1);
    mQuickPayButton[i].mVisible = false;
    mQuickPayInfo[i] = info;
    ++i;

    info = std::make_shared<LLGiveMoneyInfo>(this, PAY_BUTTON_DEFAULT_2);
    mCallbackData.push_back(info);

    mQuickPayButton[i].mLabel = llformat("L$%d", PAY_BUTTON_DEFAULT_2);
    mQuickPayButton[i].mVisible = false;
    mQuickPayInfo[i] = info;
    ++i;

    info = std::make_shared<LLGiveMoneyInfo>(this, PAY_BUTTON_DEFAULT_3);
    mCallbackData.push_back(info);

    mQuickPayButton[i].mLabel = llformat("L$%d", PAY_BUTTON_DEFAULT_3);
    mQuickPayButton[i].mVisible = false;
    mQuickPayInfo[i] = info;
    ++i;


    mAmountTextVisible = false;     // getChildView("amount text")->setVisible(false);
    mAmountVisible = false;         // getChildView("amount")->setVisible(false);

    // libcrystalfrost: getChild<LLLineEditor>("amount")->setKeystrokeCallback(&LLFloaterPay::onKeystroke, this) and
    // setPrevalidate(LLTextValidate::validateNonNegativeS32) -> the renderer's field takes digits only; its text
    // comes with "amount" and runs onKeystroke
    // <FS:Ansariel> FIRE-16812: Remember last amount paid
    std::string last_amount;
    if (sLastAmount > 0)
    {
        last_amount = llformat("%d", sLastAmount);
    }
    mAmount = last_amount;          // getChild<LLUICtrl>("amount")->setValue(last_amount);
    // </FS:Ansariel>

    info = give_money_ptr(new LLGiveMoneyInfo(this, 0));
    mCallbackData.push_back(info);

    // libcrystalfrost: childSetAction("pay btn", boost::bind(LLFloaterPay::onGive, info)); setDefaultBtn("pay btn");
    // -> onAction "give" button "pay" (Enter in the amount field is the default button)
    mPayVisible = false;            // getChildView("pay btn")->setVisible(false);
    // <FS:Ansariel> FIRE-16812: Remember last amount paid
    //getChildView("pay btn")->setEnabled(false);
    mPayEnabled = (sLastAmount > 0);    // getChildView("pay btn")->setEnabled((sLastAmount > 0));
    // </FS:Ansariel>

    // libcrystalfrost: childSetAction("cancel btn",&LLFloaterPay::onCancel,this) -> onAction "cancel"

    return true;
}

// virtual
void LLFloaterPay::onClose(bool app_quitting)
{
    // Deselect the objects
    mObjectSelection = NULL;
}

// static
void LLFloaterPay::processPayPriceReply(LLMessageSystem* msg, void **userdata)
{
    LLFloaterPay* self = (LLFloaterPay*)userdata;
    if (self)
    {
        S32 price;
        LLUUID target;

        msg->getUUIDFast(_PREHASH_ObjectData,_PREHASH_ObjectID,target);
        if (target != self->mTargetUUID)
        {
            // This is a message for a different object's pay info
            return;
        }

        msg->getS32Fast(_PREHASH_ObjectData,_PREHASH_DefaultPayPrice,price);

        if (PAY_PRICE_HIDE == price)
        {
            self->mAmountVisible = false;       // getChildView("amount")->setVisible(false);
            self->mPayVisible = false;          // getChildView("pay btn")->setVisible(false);
            self->mAmountTextVisible = false;   // getChildView("amount text")->setVisible(false);
        }
        else if (PAY_PRICE_DEFAULT == price)
        {
            self->mAmountVisible = true;
            self->mPayVisible = true;
            self->mAmountTextVisible = true;
        }
        else
        {
            // PAY_PRICE_HIDE and PAY_PRICE_DEFAULT are negative values
            // So we take the absolute value here after we have checked for those cases

            self->mAmountVisible = true;
            self->mPayVisible = true;
            self->mPayEnabled = true;           // getChildView("pay btn")->setEnabled(true);
            self->mAmountTextVisible = true;

            self->mAmount = llformat("%d", llabs(price));  // getChild<LLUICtrl>("amount")->setValue(...)
        }

        S32 num_blocks = msg->getNumberOfBlocksFast(_PREHASH_ButtonData);
        S32 i = 0;
        if (num_blocks > MAX_PAY_BUTTONS) num_blocks = MAX_PAY_BUTTONS;

        S32 max_pay_amount = 0;

        for (i=0;i<num_blocks;++i)
        {
            S32 pay_button;
            msg->getS32Fast(_PREHASH_ButtonData,_PREHASH_PayButton,pay_button,i);
            if (pay_button > 0)
            {
                std::string button_str = "L$";
                button_str += LLResMgr::getInstance()->getMonetaryString( pay_button );

                self->mQuickPayButton[i].mLabel = button_str;  // setLabelSelected / setLabelUnselected
                self->mQuickPayButton[i].mVisible = true;
                self->mQuickPayInfo[i]->mAmount = pay_button;

                if ( pay_button > max_pay_amount )
                {
                    max_pay_amount = pay_button;
                }
            }
            else
            {
                self->mQuickPayButton[i].mVisible = false;
            }
        }

        // CF-CUT(UI): the quick pay buttons are widened for the largest amount (font width of "L$" + max_pay_amount,
        // the dialog reshaped for amounts >= 100000); the renderer sizes its buttons to their labels

        for (i=num_blocks;i<MAX_PAY_BUTTONS;++i)
        {
            self->mQuickPayButton[i].mVisible = false;
        }

        self->mWaitingForPrices = false;    // libcrystalfrost
        self->changed();
    }
    msg->setHandlerFunc("PayPriceReply",NULL,NULL);
}

// static
void LLFloaterPay::payViaObject(money_callback callback, LLSafeHandle<LLObjectSelection> selection)
{
    // Object that lead to the selection, may be child
    LLViewerObject* object = selection->getPrimaryObject();
    if (!object)
        return;

    LLFloaterPay *floater = showTypedInstance("pay_object", LLSD(object->getID()));
    if (!floater)
        return;

    floater->setCallback(callback);
    // Hold onto the selection until we close
    floater->mObjectSelection = selection;

    LLSelectNode* node = selection->getFirstRootNode();
    if (!node)
    {
        // object no longer exists
        LLNotificationsUtil::add("PayObjectFailed");
        floater->closeFloater();
        return;
    }

    LLHost target_region = object->getRegion()->getHost();

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_RequestPayPrice);
    msg->nextBlockFast(_PREHASH_ObjectData);
    msg->addUUIDFast(_PREHASH_ObjectID, object->getID());
    msg->sendReliable(target_region);
    msg->setHandlerFuncFast(_PREHASH_PayPriceReply, processPayPriceReply,(void **)floater);
    floater->mWaitingForPrices = true;  // libcrystalfrost

    LLUUID owner_id;
    bool is_group = false;
    node->mPermissions->getOwnership(owner_id, is_group);

    // <FS:PP> FIRE-36849: Add tooltip to object name, for long names
    // floater->getChild<LLUICtrl>("object_name_text")->setValue(node->mName);
    floater->mObjectNameText = node->mName;     // libcrystalfrost: the text and its tooltip
    // </FS:PP>

    floater->finishPayUI(owner_id, is_group);
}

void LLFloaterPay::payDirectly(money_callback callback,
                               const LLUUID& target_id,
                               bool is_group)
{
    LLFloaterPay *floater = showTypedInstance("pay_resident", LLSD(target_id));
    if (!floater)
        return;

    floater->setCallback(callback);
    floater->mObjectSelection = NULL;

    floater->mAmountVisible = true;         // getChildView("amount")->setVisible(true);
    floater->mPayVisible = true;            // getChildView("pay btn")->setVisible(true);
    floater->mAmountTextVisible = true;     // getChildView("amount text")->setVisible(true);

    // <FS:Ansariel> FIRE-21803: Prevent cheating IM restriction via pay message
    floater->mMessageEnabled = RlvActions::canSendIM(target_id);  // getChildView("payment_message")->setEnabled(...)

    for(S32 i=0;i<MAX_PAY_BUTTONS;++i)
    {
        floater->mQuickPayButton[i].mVisible = true;
    }

    floater->finishPayUI(target_id, is_group);
}

bool LLFloaterPay::payConfirmationCallback(const LLSD& notification, const LLSD& response, give_money_ptr info)
{
    if (!info.get() || !info->mFloater)
    {
        return false;
    }

    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (option == 0)
    {
        info->mFloater->give(info->mAmount);
        info->mFloater->closeFloater();
    }

    return false;
}

void LLFloaterPay::finishPayUI(const LLUUID& target_id, bool is_group)
{
    std::string slurl;
    if (is_group)
    {
        setTitle(getString("payee_group"));
        slurl = LLSLURL("group", target_id, "inspect").getSLURLString();
    }
    else
    {
        setTitle(getString("payee_resident"));
        slurl = LLSLURL("agent", target_id, "inspect").getSLURLString();
    }
    mPayeeName = slurl;     // getChild<LLTextBox>("payee_name")->setText(slurl);
    mPayeeId = target_id;   // libcrystalfrost: the SLURL's target, for the renderer

    // Make sure the amount field has focus

    mFocusAmount = true;    // amount->setFocus(true); amount->selectAll();

    mTargetIsGroup = is_group;

    resolvePayeeName();     // libcrystalfrost
    changed();
}

// static
void LLFloaterPay::onCancel(void* data)
{
    LLFloaterPay* self = reinterpret_cast<LLFloaterPay*>(data);
    if(self)
    {
        self->closeFloater();
    }
}

// static
void LLFloaterPay::onKeystroke(void* data)
{
    LLFloaterPay* self = reinterpret_cast<LLFloaterPay*>(data);
    if(self)
    {
        // enable the Pay button when amount is non-empty and positive, disable otherwise
        std::string amtstr = self->mAmount;     // getChild<LLUICtrl>("amount")->getValue().asString()
        self->mPayEnabled = !amtstr.empty() && atoi(amtstr.c_str()) > 0;
        self->changed();
    }
}

// static
void LLFloaterPay::onGive(give_money_ptr info)
{
    if (!info.get() || !info->mFloater)
    {
        return;
    }

    LLFloaterPay* floater = info->mFloater;
    S32 amount = info->mAmount;
    if (amount == 0)
    {
        amount = atoi(floater->mAmount.c_str());   // getChild<LLUICtrl>("amount")->getValue()
    }

    // <FS:Ansariel> FIRE-16092: Make payment confirmation customizable
    //if (amount > PAY_AMOUNT_NOTIFICATION)
    if (gSavedSettings.getBOOL("FSConfirmPayments") && amount > gSavedSettings.getS32("FSPaymentConfirmationThreshold") && gStatusBar && gStatusBar->getBalance() >= amount)
    // </FS:Ansariel>
    {
        LLUUID payee_id = LLUUID::null;
        bool is_group = false;
        if (floater->mObjectSelection.notNull())
        {
            LLSelectNode* node = floater->mObjectSelection->getFirstRootNode();
            if (node)
            {
                node->mPermissions->getOwnership(payee_id, is_group);
            }
            else
            {
                // object no longer exists
                LLNotificationsUtil::add("PayObjectFailed");
                floater->closeFloater();
                return;
            }
        }
        else
        {
            is_group = floater->mTargetIsGroup;
            payee_id = floater->mTargetUUID;
        }

        // <FS:Ansariel> FIRE-24208: Skip notification if paying yourself
        //LLSD args;
        //args["TARGET"] = LLSLURL(is_group ? "group" : "agent", payee_id, "completename").getSLURLString();
        //args["AMOUNT"] = amount;

        //LLNotificationsUtil::add("PayConfirmation", args, LLSD(), boost::bind(&LLFloaterPay::payConfirmationCallback, _1, _2, info));
        if (is_group || payee_id != gAgentID)
        {
            LLSD args;
            args["TARGET"] = LLSLURL(is_group ? "group" : "agent", payee_id, "completename").getSLURLString();
            args["AMOUNT"] = amount;

            LLNotificationsUtil::add("PayConfirmation", args, LLSD(), boost::bind(&LLFloaterPay::payConfirmationCallback, _1, _2, info));
        }
        else
        {
            floater->give(amount);
            floater->closeFloater();
        }
        // </FS:Ansariel>
    }
    else
    {
        floater->give(amount);
        floater->closeFloater();
    }
}

void LLFloaterPay::give(S32 amount)
{
    if(mCallback)
    {
        // if the amount is 0, that menas that we should use the
        // text field.
        if(amount == 0)
        {
            amount = atoi(mAmount.c_str());     // getChild<LLUICtrl>("amount")->getValue()
        }
        // <FS:Ansariel> FIRE-16812: Remember last amount paid
        sLastAmount = amount;

        // Try to pay an object.
        if (mObjectSelection.notNull())
        {
            LLViewerObject* dest_object = gObjectList.findObject(mTargetUUID);
            if(dest_object)
            {
                LLViewerRegion* region = dest_object->getRegion();
                if (region)
                {
                    // Find the name of the root object
                    LLSelectNode* node = mObjectSelection->getFirstRootNode();
                    std::string object_name;
                    if (node)
                    {
                        object_name = node->mName;
                    }
                    S32 tx_type = TRANS_PAY_OBJECT;
                    if(dest_object->isAvatar()) tx_type = TRANS_GIFT;
                    mCallback(mTargetUUID, region, amount, false, tx_type, object_name);
                    mObjectSelection = NULL;

                    // request the object owner in order to check if the owner needs to be unmuted
                    LLMessageSystem* msg = gMessageSystem;
                    msg->newMessageFast(_PREHASH_RequestObjectPropertiesFamily);
                    msg->nextBlockFast(_PREHASH_AgentData);
                    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
                    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
                    msg->nextBlockFast(_PREHASH_ObjectData);
                    msg->addU32Fast(_PREHASH_RequestFlags, OBJECT_PAY_REQUEST );
                    msg->addUUIDFast(_PREHASH_ObjectID,     mTargetUUID);
                    msg->sendReliable( region->getHost() );
                }
            }
            else
            {
                LLNotificationsUtil::add("PayObjectFailed");
            }
        }
        else
        {
            // just transfer the L$
            std::string paymentMessage(mPaymentMessage);    // getChild<LLLineEditor>("payment_message")->getValue()
            mCallback(mTargetUUID, gAgent.getRegion(), amount, mTargetIsGroup, TRANS_GIFT, (paymentMessage.empty() ? LLStringUtil::null : paymentMessage));

            // check if the payee needs to be unmuted
            LLMuteList::getInstance()->autoRemove(mTargetUUID, LLMuteList::AR_MONEY);
        }
    }
}

// ---- libcrystalfrost: the floater registry stand-in and the renderer's window -------------------------------------

// static
LLFloaterPay* LLFloaterPay::findInstance(const std::string& name, const LLSD& key)
{
    auto found = sInstances.find(instanceKey(name, key));
    return (found != sInstances.end() && !found->second->mDead) ? found->second.get() : nullptr;
}

// static
LLFloaterPay* LLFloaterPay::showTypedInstance(const std::string& name, const LLSD& key)
{
    // LLFloaterReg::showTypedInstance(name, key): the instance for that key (built and postBuild() the first time),
    // opened and brought to the front
    LLFloaterPay* floater = findInstance(name, key);
    if (!floater)
    {
        const std::string instance_key = instanceKey(name, key);
        sInstances.erase(instance_key);     // a dead one waiting for its deletion
        std::unique_ptr<LLFloaterPay> created(new LLFloaterPay(name, key));
        floater = created.get();
        sInstances[instance_key] = std::move(created);
        floater->postBuild();
    }
    floater->mOpened = false;   // "open" (again) at the next flush: the renderer shows it in front
    floater->changed();
    return floater;
}

void LLFloaterPay::closeFloater(bool app_quitting)
{
    if (mDead)
    {
        return;
    }
    onClose(app_quitting);
    mDead = true;
    if (mWaitingForPrices && gMessageSystem)
    {
        // ~LLFloaterPay(): "In case this floater is currently waiting for a reply." (now: the reply can't reach a
        // floater that is going away)
        gMessageSystem->setHandlerFuncFast(_PREHASH_PayPriceReply, 0, 0);
        mWaitingForPrices = false;
    }
    for (give_money_ptr& info : mCallbackData)
    {
        info->mFloater = NULL;  // the confirmation can't reach it any more (~LLFloaterPay())
    }
    LLSD message;
    message["kind"] = "close";
    message["key"] = mInstanceKey;
    cf::uimodel::publish(PAY_CHANNEL, message);
}

void LLFloaterPay::resolvePayeeName()
{
    mNameConnection.disconnect();
    mPayeeDisplayName.clear();
    if (mPayeeId.isNull())
    {
        return;
    }
    const std::string instance_key = mInstanceKey;
    if (mTargetIsGroup)
    {
        std::string group_name;
        if (gCacheName && gCacheName->getGroupName(mPayeeId, group_name))
        {
            mPayeeDisplayName = group_name;
        }
        else if (gCacheName)
        {
            mNameConnection = gCacheName->getGroup(mPayeeId,
                [instance_key](const LLUUID& id, const std::string& name, bool is_group)
                {
                    auto found = sInstances.find(instance_key);
                    if (found != sInstances.end() && !found->second->mDead)
                    {
                        found->second->mPayeeDisplayName = name;
                        found->second->changed();
                    }
                });
        }
    }
    else
    {
        LLAvatarName av_name;
        if (LLAvatarNameCache::get(mPayeeId, &av_name))
        {
            mPayeeDisplayName = av_name.getCompleteName();
        }
        else
        {
            mNameConnection = LLAvatarNameCache::get(mPayeeId,
                [instance_key](const LLUUID& id, const LLAvatarName& av_name)
                {
                    auto found = sInstances.find(instance_key);
                    if (found != sInstances.end() && !found->second->mDead)
                    {
                        found->second->mPayeeDisplayName = av_name.getCompleteName();
                        found->second->changed();
                    }
                });
        }
    }
}

LLSD LLFloaterPay::getState() const
{
    LLSD state;
    state["key"] = mInstanceKey;
    state["floater"] = mName;
    state["id"] = mTargetUUID;
    state["object"] = (mName == "pay_object");
    state["group"] = mTargetIsGroup;
    state["title"] = mTitle;
    state["payee_slurl"] = mPayeeName;
    state["payee_id"] = mPayeeId;
    state["payee_name"] = mPayeeDisplayName;
    state["name"] = mPayeeDisplayName;
    state["object_name"] = mObjectNameText;
    LLSD buttons = LLSD::emptyArray();
    for (S32 i = 0; i < MAX_PAY_BUTTONS; ++i)
    {
        LLSD button;
        button["label"] = mQuickPayButton[i].mLabel;
        button["amount"] = mQuickPayInfo[i] ? mQuickPayInfo[i]->mAmount : 0;
        button["visible"] = mQuickPayButton[i].mVisible;
        buttons.append(button);
    }
    state["buttons"] = buttons;
    state["amount"] = mAmount;
    state["amount_visible"] = mAmountVisible;
    state["amount_text_visible"] = mAmountTextVisible;
    state["pay_visible"] = mPayVisible;
    state["pay_enabled"] = mPayEnabled;
    state["message_visible"] = (mName == "pay_resident");   // floater_pay_object.xml has no payment message
    state["message_enabled"] = mMessageEnabled;
    state["message"] = mPaymentMessage;
    state["message_max_bytes"] = 127;   // floater_pay.xml max_length_bytes
    state["waiting"] = mWaitingForPrices;
    state["focus_amount"] = mFocusAmount;
    return state;
}

// static
void LLFloaterPay::flush()
{
    for (auto it = sInstances.begin(); it != sInstances.end(); )
    {
        LLFloaterPay* floater = it->second.get();
        if (floater->mDead)
        {
            it = sInstances.erase(it);  // closed during the frame: destroyed now
            continue;
        }
        if (floater->mChanged)
        {
            floater->mChanged = false;
            LLSD message = floater->getState();
            message["kind"] = floater->mOpened ? "state" : "open";
            floater->mOpened = true;
            floater->mFocusAmount = false;
            cf::uimodel::publish(PAY_CHANNEL, message);
        }
        ++it;
    }
}

// static
void LLFloaterPay::destroyAll()
{
    for (auto& entry : sInstances)
    {
        if (!entry.second->mDead)
        {
            entry.second->onClose(true);
            entry.second->mDead = true;
        }
    }
    sInstances.clear();
}

void LLFloaterPay::onAction(const LLSD& in)
{
    const std::string action = in["action"].asString();
    // the widgets' values that came with the action
    if (in.has("amount"))
    {
        // LLTextValidate::validateNonNegativeS32: digits only (the renderer's field already filters)
        std::string text = in["amount"].asString();
        std::string digits;
        for (char c : text)
        {
            if (c >= '0' && c <= '9')
            {
                digits += c;
            }
        }
        if (digits != mAmount)
        {
            mAmount = digits;
            onKeystroke(this);
        }
    }
    if (in.has("message"))
    {
        std::string message = in["message"].asString();
        if ((S32)message.size() > 127)
        {
            message = utf8str_truncate(message, 127);   // max_length_bytes="127"
        }
        mPaymentMessage = message;
    }

    if (action == "give")
    {
        // a quick pay button (0..3) or the Pay button ("pay")
        if (in["button"].isInteger())
        {
            const S32 index = in["button"].asInteger();
            if (index >= 0 && index < MAX_PAY_BUTTONS && mQuickPayButton[index].mVisible)
            {
                onGive(mQuickPayInfo[index]);
            }
        }
        else if (mPayVisible && mPayEnabled)
        {
            onGive(mCallbackData.back());   // the "pay btn" info (amount 0: the field)
        }
    }
    else if (action == "cancel" || action == "close")
    {
        onCancel(this);
    }
}

//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// Namespace LLFloaterPayUtil
//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
void LLFloaterPayUtil::registerFloater()
{
    // Sneaky, use same code but different XML for dialogs
    // libcrystalfrost: "pay_resident" (floater_pay.xml) and "pay_object" (floater_pay_object.xml) are the renderer's
    // windows (cf::pay::isRendererWindow); nothing registers with LLFloaterReg
}

void LLFloaterPayUtil::payViaObject(money_callback callback,
                                    LLSafeHandle<LLObjectSelection> selection)
{
    LLFloaterPay::payViaObject(callback, selection);
}

void LLFloaterPayUtil::payDirectly(money_callback callback,
                                   const LLUUID& target_id,
                                   bool is_group)
{
    LLFloaterPay::payDirectly(callback, target_id, is_group);
}

// ---- libcrystalfrost: the renderer's pay windows ------------------------------------------------------------------

namespace cf
{
    namespace pay
    {
        const std::string CHANNEL = PAY_CHANNEL;

        namespace
        {
            LLFloaterPay* findByKey(const std::string& key)
            {
                const size_t bar = key.find('|');
                if (bar == std::string::npos)
                {
                    return nullptr;
                }
                return LLFloaterPay::findInstance(key.substr(0, bar), LLSD(key.substr(bar + 1)));
            }

            void onAction(const LLSD& in)
            {
                const std::string action = in["action"].asString();
                if (action == "refresh")
                {
                    LLFloaterPay::flush();
                    return;
                }
                if (LLFloaterPay* floater = findByKey(in["key"].asString()))
                {
                    floater->onAction(in);
                }
            }
        }

        bool isRendererWindow(const std::string& floater_name)
        {
            return floater_name == "pay_resident" || floater_name == "pay_object";
        }

        void hideWindow(const std::string& floater_name, const LLSD& key)
        {
            if (LLFloaterPay* floater = LLFloaterPay::findInstance(floater_name, key))
            {
                floater->closeFloater();
            }
        }

        bool windowVisible(const std::string& floater_name, const LLSD& key)
        {
            return LLFloaterPay::findInstance(floater_name, key) != nullptr;
        }

        void init()
        {
            static bool sDone = false;
            if (sDone)
            {
                return;
            }
            sDone = true;
            uimodel::registerHandler(CHANNEL, &onAction);
            uimodel::registerFlush(&LLFloaterPay::flush);
        }

        void logout()
        {
            LLFloaterPay::destroyAll();
            if (gMessageSystem)
            {
                gMessageSystem->setHandlerFuncFast(_PREHASH_PayPriceReply, 0, 0);
            }
            LLSD message;
            message["kind"] = "reset";
            uimodel::publish(CHANNEL, message);
        }

        void test(const LLSD& in)
        {
            // {"op":"pay_test","what":"resident","id":<uuid>,"balance":<L$>}: LLAvatarActions::pay()'s floater
            // (LLFloaterPayUtil::payDirectly(&give_money, id, false)); "balance" sets the status bar's balance first
            // (the confirmation threshold reads it). The renderer's actions then go to channel "pay" as usual.
            if (in.has("balance") && gStatusBar)
            {
                gStatusBar->setBalance(in["balance"].asInteger());
            }
            const std::string what = in["what"].asString();
            if (what == "resident" || what == "group")
            {
                LLFloaterPayUtil::payDirectly(&give_money, in["id"].asUUID(), what == "group");
            }
        }
    }
}
