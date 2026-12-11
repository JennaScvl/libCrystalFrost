/**
 * @file llscriptfloater.cpp
 * @brief LLScriptFloater class definition
 *
 * $LicenseInfo:firstyear=2009&license=viewerlgpl$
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
#include "llscriptfloater.h"
#include "llagentcamera.h"

#include "llchannelmanager.h"
#include "llchiclet.h"
#include "llchicletbar.h"
#include "llfloaterreg.h"
#include "lllslconstants.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llscreenchannel.h"
#include "llsyswellwindow.h"
#include "lltoastnotifypanel.h"
// CF-CUT(UI): lltoastscripttextbox.h (the text box form is the renderer's)
#include "lltrans.h"
#include "llviewerobjectlist.h"
#include "llviewerwindow.h"
#include "llviewercontrol.h"   // libcrystalfrost: upstream gets it through the precompiled header
// CF-CUT(UI): llfloaterimsession.h (unused here)

#include "llwindow.h"   // <FS:CR> flashIcon()
#include "lltoolbarview.h"      // <FS:Zi> script dialogs position
// <FS:Zi> Dialog Stacking browser
// CF-CUT(UI): dialogstack.h (the dialog stacking browser is the renderer's)
#include "llbutton.h"
// CF-CUT(UI): llnavigationbar.h (getTopPad: the renderer places the dialogs)
// CF-PORT-NEXT(OMNIFILTER): omnifilterengine.h   // Omnifilter support
#include "cf_notify_bridge.h"     // libcrystalfrost: the renderer builds the script windows
// </FS:Zi>

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

LLUUID notification_id_to_object_id(const LLUUID& notification_id)
{
    LLNotificationPtr notification = LLNotifications::getInstance()->find(notification_id);
    if(notification)
    {
        return notification->getPayload()["object_id"].asUUID();
    }
    return LLUUID::null;
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////
// libcrystalfrost: LLScriptFloater (the dockable floater holding the script form, its position, docking, the
// animated V1 dialogs, the dialog stacking browser and transparency) is the renderer's. CF-CUT(UI): the library
// informs the renderer's main thread (cf::notify, port/cf_notify_bridge.h), which builds the window itself and
// places it from the ScriptDialogsPosition, FSAnimatedScriptDialogs, FSScriptDialogNoTransparency and
// FSRowsPerScriptDialog settings. Its responses come back through cf::notify::respond(): a button or the text
// box responds to the notification as LLToastNotifyPanel / LLToastScriptTextbox do, and closing the window
// runs LLScriptFloater::onClose (removeNotification).
//////////////////////////////////////////////////////////////////////////

bool LLScriptFloater::toggle(const LLUUID& notification_id)
{
    // Firestorm hides an existing floater here (a chiclet click); the renderer's window for a notification is
    // created once, so this only shows.
    show(notification_id);

    LLChicletPanel * chiclet_panelp = LLChicletBar::getInstance()->getChicletPanel();
    if (NULL != chiclet_panelp)
    {
        chiclet_panelp->setChicletToggleState(notification_id, true);
    }

    return true;
}

LLScriptFloater* LLScriptFloater::show(const LLUUID& notification_id)
{
    cf::notify::showScriptFloater(notification_id);
    return nullptr;
}

void LLScriptFloater::close(const LLUUID& notification_id)
{
    cf::notify::closeScriptFloater(notification_id);
}

// LLScriptFloater::onClose(false): the renderer's window was closed by the user
void LLScriptFloater::onClose(const LLUUID& notification_id)
{
    if(notification_id.notNull())
    {
        LLScriptFloaterManager::getInstance()->removeNotification(notification_id);
    }
}

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

LLScriptFloaterManager::LLScriptFloaterManager()
        : mDialogLimitationsSlot()
// <FS:Zi> script dialogs position
,   mNavigationPanelPad(-1),    // The height of the favorite and navigation panels might not be known yet
    mFavoritesPanelPad(-1)      // so don't fill the values in here yet, but remember to do it at first use
// </FS:Zi>
{
}

void LLScriptFloaterManager::onAddNotification(const LLUUID& notification_id)
{
    if(notification_id.isNull())
    {
        LL_WARNS() << "Invalid notification ID" << LL_ENDL;
        return;
    }

    if (!mDialogLimitationsSlot.connected())
    {
        LLPointer<LLControlVariable> cntrl_ptr = gSavedSettings.getControl("ScriptDialogLimitations");
        if (cntrl_ptr.notNull())
        {
            mDialogLimitationsSlot = cntrl_ptr->getCommitSignal()->connect(boost::bind(&clearScriptNotifications));
        }
        else
        {
            LL_WARNS() << "Unable to set signal on setting 'ScriptDialogLimitations'" << LL_ENDL;
        }
    }

    // get scripted Object's ID
    LLUUID object_id = notification_id_to_object_id(notification_id);

    // CF-PORT-NEXT(OMNIFILTER): the Omnifilter (off by default: OmnifilterEnabled 0)
    //// <FS:Zi> Omnifilter support
    //// Cache the pointer to the omnifilter engine, as it should not change.
    //static OmnifilterEngine *instance = OmnifilterEngine::getInstance();
    //static LLCachedControl<bool> use_omnifilter(gSavedSettings, "OmnifilterEnabled", false);
    //if (use_omnifilter)
    //{
    //    LLNotificationPtr notification = LLNotifications::instance().find(notification_id);
//
    //    OmnifilterEngine::Haystack haystack;
    //    haystack.mContent = notification->getMessage();
//
    //    if (notification->getName() == "ScriptDialog")   // ScriptDialogGroup seems not to be in use anymore?
    //    {
    //        haystack.mType = OmnifilterEngine::eType::ScriptDialog;
    //        haystack.mSenderName = notification->getPayload()["object_name"].asString();
    //        haystack.mOwnerID = notification->getPayload()["owner_id"];
    //        // <FS:minerjr> [FIRE-36647] - Add Script Dialog Buttons to OmniFilter Content
    //        // If there are form elements (Script Dialog Buttons), then we want to parse out the name of the button
    //        // and add them to the mContent.
    //        if (notification->hasFormElements())
    //        {
    //            LLNotificationFormPtr script_form = notification->getForm();
    //            // Get the number of elements and loop over each of them.
    //            S32 number_of_elements = script_form->getNumElements();
    //            for (S32 element_idx = 0; element_idx < number_of_elements; element_idx++)
    //            {
    //                LLSD element = script_form->getElement(element_idx);
    //                // If the element has a name, then append the name to the mContent.
    //                if (element.has("name"))
    //                {
    //                    haystack.mContent += "\nbutton_name=" + element["name"].asString();
    //                }
    //            }
    //        }
    //        // </FS:minerjr> [FIRE-36647]
    //    }
    //    else if (notification->getName() == "ObjectGiveItem")    // what about OwnObjectGiveItem?
    //    {
    //        // "description":"\'Object Name\'  ( http://slurl.com/secondlife/Region%20Name/x/y/z )"
    //        std::vector<std::string> params;
    //        std::string description = notification->asLLSD()["responder_sd"]["description"].asString();
    //        if (!description.empty())
    //        {
    //            if (LLGridManager::instance().isInSecondLife())
    //            {
    //                LLStringUtil::getTokens(description, params, "/");
    //                if (params.size() != 7)
    //                {
    //                    LL_WARNS("Omnifilter")
    //                        << "Description parameter tokens not expected size of 7: " << params.size()
    //                        << " - Request was: " << notification->asLLSD()
    //                        << LL_ENDL;
    //                    haystack.mRegionName = LLTrans::getString("UnknownRegion");
    //                }
    //                else
    //                {
    //                    haystack.mRegionName = LLURI::unescape(params.at(params.size() - 4));
    //                }
    //            }
    //            else
    //            {
    //                // OpenSim handles notification descriptions a little differently
    //                constexpr std::string_view location_key = "located at ";
    //                auto location_pos_start = description.find(location_key);
    //                auto location_pos_end = description.find(" <", location_pos_start);
    //                if (location_pos_start != std::string_view::npos && location_pos_end != std::string_view::npos)
    //                {
    //                    location_pos_start += location_key.size();
    //                    haystack.mRegionName = description.substr(location_pos_start, location_pos_end - location_pos_start);
    //                }
    //                else
    //                {
    //                    haystack.mRegionName.clear();
    //                }
    //            }
    //        }
//
    //        haystack.mType = OmnifilterEngine::eType::InventoryOffer;
    //        haystack.mSenderName = notification->asLLSD()["responder_sd"]["from_name"].asString();
    //        haystack.mOwnerID = notification->getPayload()["from_id"];
    //    }
    //    else if (notification->getName() == "LoadWebPage")
    //    {
    //        haystack.mType = OmnifilterEngine::eType::URLRequest;
    //        haystack.mSenderName = notification->getPayload()["object_name"].asString();
    //        haystack.mOwnerID = notification->getPayload()["owner_id"];
    //    }
    //    else
    //    {
    //        LL_WARNS("Omnifilter") << "unknown notification name: " << notification->getName() << LL_ENDL;
    //    }
//
    //    const OmnifilterEngine::Needle* needle = instance->match(haystack);
    //    if (needle)
    //    {
    //        LLSD response = notification->getResponseTemplate();
//
    //        if (response.has(TEXTBOX_MAGIC_TOKEN))
    //        {
    //            response[TEXTBOX_MAGIC_TOKEN] = needle->mTextBoxReply;
    //            if (response[TEXTBOX_MAGIC_TOKEN].asString().empty())
    //            {
    //                // so we can distinguish between a successfully
    //                // submitted blank textbox, and an ignored toast
    //                response[TEXTBOX_MAGIC_TOKEN] = true;
    //            }
    //        }
    //        else
    //        {
    //            if (!needle->mButtonReply.empty())
    //            {
    //                response[needle->mButtonReply] = true;
    //            }
    //        }
//
    //        // If the need contains a reply delay, we want to trigger a delay.
    //        if (needle->mReplyDelay > 0.0f)
    //        {
    //            instance->createDelayedResponse(notification, response, needle->mReplyDelay);
    //        }
    //        // Else, there is no delay, so fire the message off normally.
    //        else
    //        {
    //            // this will result in DialogStack complaining that there is no matching dialog to remove
    //            // but that should not break anything
    //            notification->respond(response);
    //        }
    //        return;
    //    }
    //}
    //// </FS:Zi>

    // Need to indicate of "new message" for object chiclets according to requirements
    // specified in the Message Bar design specification. See EXT-3142.
    bool set_new_message = false;
    EObjectType obj_type = getObjectType(notification_id);

    // LLDialog can spawn only one instance, LLLoadURL and LLGiveInventory can spawn unlimited number of instances
    if(OBJ_SCRIPT == obj_type)
    {
        static LLCachedControl<U32> script_dialog_limitations(gSavedSettings, "ScriptDialogLimitations", 0);
        script_notification_map_t::const_iterator it = mNotifications.end();
        switch (script_dialog_limitations)
        {
            case SCRIPT_PER_CHANNEL:
            {
                // If an Object spawns more-than-one floater per channel, only the newest one is shown.
                // The previous is automatically closed.
                LLNotificationPtr notification = LLNotifications::instance().find(notification_id);
                if (notification)
                {
                    it = findUsingObjectIdAndChannel(object_id, notification->getPayload()["chat_channel"].asInteger());
                }
                break;
            }
            case SCRIPT_ATTACHMENT_PER_CHANNEL:
            {
                LLViewerObject* objectp = gObjectList.findObject(object_id);
                if (objectp && objectp->getAttachmentItemID().notNull()) //in user inventory
                {
                    LLNotificationPtr notification = LLNotifications::instance().find(notification_id);
                    if (notification)
                    {
                        it = findUsingObjectIdAndChannel(object_id, notification->getPayload()["chat_channel"].asInteger());
                    }
                }
                else
                {
                    it = findUsingObjectId(object_id);
                }
                break;
            }
            case SCRIPT_HUD_PER_CHANNEL:
            {
                LLViewerObject* objectp = gObjectList.findObject(object_id);
                if (objectp && objectp->isHUDAttachment())
                {
                    LLNotificationPtr notification = LLNotifications::instance().find(notification_id);
                    if (notification)
                    {
                        it = findUsingObjectIdAndChannel(object_id, notification->getPayload()["chat_channel"].asInteger());
                    }
                }
                else
                {
                    it = findUsingObjectId(object_id);
                }
                break;
            }
            case SCRIPT_HUD_UNCONSTRAINED:
            {
                LLViewerObject* objectp = gObjectList.findObject(object_id);
                if (objectp && objectp->isHUDAttachment())
                {
                    // don't remove existing floaters
                    break;
                }
                else
                {
                    it = findUsingObjectId(object_id);
                }
                break;
            }
            // <FS:Ansariel> FIRE-21224: Unconstrained script dialog option
            case SCRIPT_UNCONSTRAINED:
                // Do nothing here - unlimited dialog spam!
                break;
            // </FS:Ansariel>
            case SCRIPT_PER_OBJECT:
            default:
            {
                // If an Object spawns more-than-one floater, only the newest one is shown.
                // The previous is automatically closed.
                it = findUsingObjectId(object_id);
                break;
            }
        }

        if(it != mNotifications.end())
        {
            LLUUID old_id = it->first; // copy LLUUID to prevent use after free when it is erased below
            LLChicletPanel * chiclet_panelp = LLChicletBar::getInstance()->getChicletPanel();
            if (NULL != chiclet_panelp)
            {
                LLIMChiclet * chicletp = chiclet_panelp->findChiclet<LLIMChiclet>(old_id);
                if (NULL != chicletp)
                {
                    // Pass the new_message icon state further.
                    set_new_message = chicletp->getShowNewMessagesIcon();
                    chicletp->hidePopupMenu();
                }
            }

            // CF-CUT(UI): the floater is the renderer's; its focus only sets the chiclet's "new message" indicator
            //LLScriptFloater* floater = LLFloaterReg::findTypedInstance<LLScriptFloater>("script_floater", old_id);
            //if (floater)
            //{
            //    // Generate chiclet with a "new message" indicator if a docked window was opened but not in focus. See EXT-3142.
            //    set_new_message |= !floater->hasFocus();
            //}

            removeNotification(old_id);
        }
    }

    mNotifications.insert(std::make_pair(notification_id, object_id));

    LLChicletPanel * chiclet_panelp = LLChicletBar::getInstance()->getChicletPanel();
    if (NULL != chiclet_panelp)
    {
        // Create inventory offer chiclet for offer type notifications
        if( OBJ_GIVE_INVENTORY == obj_type )
        {
            chiclet_panelp->createChiclet<LLInvOfferChiclet>(notification_id);
        }
        else
        {
            chiclet_panelp->createChiclet<LLScriptChiclet>(notification_id);
        }
    }

    LLIMWellWindow::getInstance()->addObjectRow(notification_id, set_new_message);

    LLSD data;
    data["notification_id"] = notification_id;
    data["new_message"] = set_new_message;
    data["unread"] = 1; // each object has got only one floater
    mNewObjectSignal(data);

    // <FS:CR> Flash or bounce the app icon on new script dialog
    LLWindow* viewer_window = gViewerWindow->getWindow();
    if (viewer_window && gSavedSettings.getBOOL("FSFlashOnScriptDialog"))
    {
        viewer_window->flashIcon(5.f);
    }
    // </FS:CR>

    toggleScriptFloater(notification_id, set_new_message);
}

void LLScriptFloaterManager::removeNotification(const LLUUID& notification_id)
{
    LLNotificationPtr notification = LLNotifications::instance().find(notification_id);
    if (notification != NULL && !notification->isCancelled())
    {
        LLNotificationsUtil::cancel(notification);
    }

    onRemoveNotification(notification_id);
}

void LLScriptFloaterManager::onRemoveNotification(const LLUUID& notification_id)
{
    if(notification_id.isNull())
    {
        LL_WARNS() << "Invalid notification ID" << LL_ENDL;
        return;
    }

    // CF-CUT(UI): DialogStack::instance().pop(notification_id);   // <FS:Zi> Dialog Stacking browser (the renderer's)

    // remove related chiclet
    if (LLChicletBar::instanceExists())
    {
        LLChicletPanel * chiclet_panelp = LLChicletBar::getInstance()->getChicletPanel();
        if (NULL != chiclet_panelp)
        {
            chiclet_panelp->removeChiclet(notification_id);
        }
    }

    LLIMWellWindow* im_well_window = LLIMWellWindow::findInstance();
    if (im_well_window)
    {
        im_well_window->removeObjectRow(notification_id);
    }

    mNotifications.erase(notification_id);

    // close floater
    // CF-CUT(UI): the floater is the renderer's (it remembers its own position)
    //LLScriptFloater* floater = LLFloaterReg::findTypedInstance<LLScriptFloater>("script_floater", notification_id);
    //if(floater)
    //{
    //    floater->savePosition();
    //    floater->setNotificationId(LLUUID::null);
    //    floater->closeFloater();
    //}
    LLScriptFloater::close(notification_id);
}

void LLScriptFloaterManager::toggleScriptFloater(const LLUUID& notification_id, bool set_new_message)
{
    LLSD data;
    data["notification_id"] = notification_id;
    data["new_message"] = set_new_message;
    mToggleFloaterSignal(data);

    // toggle floater
    LLScriptFloater::toggle(notification_id);
}

LLUUID LLScriptFloaterManager::findObjectId(const LLUUID& notification_id)
{
    script_notification_map_t::const_iterator it = mNotifications.find(notification_id);
    if(mNotifications.end() != it)
    {
        return it->second;
    }
    return LLUUID::null;
}

LLUUID LLScriptFloaterManager::findNotificationId(const LLUUID& object_id)
{
    if(object_id.notNull())
    {
        script_notification_map_t::const_iterator it = findUsingObjectId(object_id);
        if(mNotifications.end() != it)
        {
            return it->first;
        }
    }
    return LLUUID::null;
}

// static
LLScriptFloaterManager::EObjectType LLScriptFloaterManager::getObjectType(const LLUUID& notification_id)
{
    if(notification_id.isNull())
    {
        LL_WARNS() << "Invalid notification ID" << LL_ENDL;
        return OBJ_UNKNOWN;
    }

    static const object_type_map TYPE_MAP = initObjectTypeMap();

    LLNotificationPtr notification = LLNotificationsUtil::find(notification_id);
    object_type_map::const_iterator it = TYPE_MAP.find(notification->getName());
    if(it != TYPE_MAP.end())
    {
        return it->second;
    }

    LL_WARNS() << "Unknown object type: " << notification->getName() << LL_ENDL;
    return OBJ_UNKNOWN;
}

// static
std::string LLScriptFloaterManager::getObjectName(const LLUUID& notification_id)
{
    using namespace LLNotificationsUI;
    LLNotificationPtr notification = LLNotifications::getInstance()->find(notification_id);
    if(!notification)
    {
        LL_WARNS() << "Invalid notification" << LL_ENDL;
        return LLStringUtil::null;
    }

    std::string text;

    switch(LLScriptFloaterManager::getObjectType(notification_id))
    {
    case LLScriptFloaterManager::OBJ_SCRIPT:
        text = notification->getSubstitutions()["TITLE"].asString();
        break;
    case LLScriptFloaterManager::OBJ_LOAD_URL:
        text = notification->getSubstitutions()["OBJECTNAME"].asString();
        break;
    case LLScriptFloaterManager::OBJ_GIVE_INVENTORY:
        text = notification->getSubstitutions()["OBJECTFROMNAME"].asString();
        break;
    default:
        text = LLTrans::getString("object");
        break;
    }

    return text;
}

//static
LLScriptFloaterManager::object_type_map LLScriptFloaterManager::initObjectTypeMap()
{
    object_type_map type_map;
    type_map["ScriptDialog"] = OBJ_SCRIPT;
    type_map["ScriptDialogGroup"] = OBJ_SCRIPT;
    type_map["LoadWebPage"] = OBJ_LOAD_URL;
    type_map["ObjectGiveItem"] = OBJ_GIVE_INVENTORY;
    type_map["OwnObjectGiveItem"] = OBJ_GIVE_INVENTORY; // <FS:Ansariel> Fix log warning about unkown script message type
    return type_map;
}

LLScriptFloaterManager::script_notification_map_t::const_iterator LLScriptFloaterManager::findUsingObjectId(const LLUUID& object_id)
{
    script_notification_map_t::const_iterator it = mNotifications.begin();
    for(; mNotifications.end() != it; ++it)
    {
        if(object_id == it->second)
        {
            return it;
        }
    }
    return mNotifications.end();
}

LLScriptFloaterManager::script_notification_map_t::const_iterator LLScriptFloaterManager::findUsingObjectIdAndChannel(const LLUUID& object_id, S32 im_channel)
{
    script_notification_map_t::const_iterator it = mNotifications.begin();
    for (; mNotifications.end() != it; ++it)
    {
        if (object_id == it->second)
        {
            LLNotificationPtr notification = LLNotifications::instance().find(it->first);
            if (notification && (im_channel == notification->getPayload()["chat_channel"].asInteger()))
            {
                return it;
            }
        }
    }
    return mNotifications.end();
}

void LLScriptFloaterManager::saveFloaterPosition(const LLUUID& object_id, const FloaterPositionInfo& fpi)
{
    if(object_id.notNull())
    {
        LLScriptFloaterManager::getInstance()->mFloaterPositions[object_id] = fpi;
    }
    else
    {
        LL_WARNS() << "Invalid object id" << LL_ENDL;
    }
}

bool LLScriptFloaterManager::getFloaterPosition(const LLUUID& object_id, FloaterPositionInfo& fpi)
{
    floater_position_map_t::const_iterator it = mFloaterPositions.find(object_id);
    if(LLScriptFloaterManager::getInstance()->mFloaterPositions.end() != it)
    {
        fpi = it->second;
        return true;
    }
    return false;
}

void LLScriptFloaterManager::setFloaterVisible(const LLUUID& notification_id, bool visible)
{
    // CF-CUT(UI): the floater is the renderer's (nothing calls this in Firestorm's script paths)
    //LLScriptFloater* floater = LLFloaterReg::findTypedInstance<LLScriptFloater>(
    //    "script_floater", notification_id);
    //if(floater)
    //{
    //    floater->setVisible(visible);
    //}
}

//static
void LLScriptFloaterManager::clearScriptNotifications()
{
    LLScriptFloaterManager* inst = LLScriptFloaterManager::getInstance();
    static const object_type_map TYPE_MAP = initObjectTypeMap();

    script_notification_map_t::const_iterator ntf_it = inst->mNotifications.begin();
    while (inst->mNotifications.end() != ntf_it)
    {
        LLUUID notification_id = ntf_it->first;
        ntf_it++; // onRemoveNotification() erases notification
        LLNotificationPtr notification = LLNotifications::instance().find(notification_id);
        if (notification)
        {
            object_type_map::const_iterator map_it = TYPE_MAP.find(notification->getName());
            if (map_it != TYPE_MAP.end() && map_it->second == OBJ_SCRIPT)
            {
                if (notification != NULL && !notification->isCancelled())
                {
                    LLNotificationsUtil::cancel(notification);
                }
                inst->onRemoveNotification(notification_id);
            }
        }
    }
}


// static
bool LLScriptFloater::isScriptTextbox(LLNotificationPtr notification)
{
    // get a form for the notification
    LLNotificationFormPtr form(notification->getForm());

    if (form)
    {
        // get number of elements in the form
        int num_options = form->getNumElements();

        // if ANY of the buttons have the magic lltextbox string as
        // name, then treat the whole dialog as a simple text entry
        // box (i.e. mixed button and textbox forms are not supported)
        for (int i=0; i<num_options; ++i)
        {
            LLSD form_element = form->getElement(i);
            if (form_element["name"].asString() == TEXTBOX_MAGIC_TOKEN)
            {
                return true;
            }
        }
    }

    return false;
}

// EOF
