/**
 * @file cf_object_messages.cpp
 * @brief The object message handlers from newview/llviewermessage.cpp
 *        (process_object_update, process_compressed_object_update,
 *        process_cached_object_update, process_terse_object_update_improved,
 *        process_kill_object), process_avatar_appearance, and the FIRE-12004
 *        attachment refresh timer they use.
 *
 * libcrystalfrost port: bodies are copied verbatim from Firestorm's
 * llviewermessage.cpp; removed code is marked CF-CUT. The handlers are
 * declared in seams/llviewermessage.h; client/cf_session.cpp registers them
 * as llstartup.cpp register_viewer_callbacks() does.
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
#include "cf_object_description.h"   // libcrystalfrost
#include "llviewermessage.h"

#include "lleventtimer.h"
#include "message.h"

#include "llagent.h"
#include "llfollowcam.h"
#include "llfollowcamparams.h"
#include "llagentcamera.h"
#include "llanimationstates.h"
#include "llattachmentsmgr.h"
#include "llcontrolavatar.h"
#include "llselectmgr.h"
#include "llviewernetwork.h"
#include "llfloaterpreference.h"
#include "llviewercontrol.h"
#include "llviewerdisplay.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "llvovolume.h"
#include "llworld.h"
#include "pipeline.h"
// CF-CUT(STATS): #include "llviewerstatsrecorder.h"
// CF-CUT(UI): #include "fscommon.h" (FSCommon::report_to_nearby_chat)

// <FS:Ansariel> Trigger refresh attachments if attachments get detached after TP finished
class FSHelloToKokuaRefreshAttachmentsTimer : public LLEventTimer
{
public:
    FSHelloToKokuaRefreshAttachmentsTimer() : LLEventTimer(5.f)
    {
        mEventTimer.stop();
    }

    bool tick()
    {
        if (gSavedSettings.getBOOL("FSExperimentalLostAttachmentsFixReport"))
        {
            // CF-CUT(UI): FSCommon::report_to_nearby_chat("Refreshing attachments...");
        }
        mEventTimer.stop();
        LLAttachmentsMgr::instance().refreshAttachments();
        return false;
    }

    void triggerRefresh()
    {
        mEventTimer.start();
    }
};
FSHelloToKokuaRefreshAttachmentsTimer gFSRefreshAttachmentsTimer;
// </FS:Ansariel>

// update_attached_sounds() and the postponed sound list it walks: port/cf_sound_messages.cpp

// *TODO: Remove this dependency, or figure out a better way to handle
// this hack.
// CF-CUT(STATS): extern U32Bits gObjectData; (bandwidth stats counter)

void process_object_update(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    // Update the data counters
    // CF-CUT(STATS): gObjectData += getReceiveCompressedSize() or getReceiveSize()

    // Update the object...
    S32 old_num_objects = gObjectList.mNumNewObjects;
    gObjectList.processObjectUpdate(mesgsys, user_data, OUT_FULL);
    if (old_num_objects != gObjectList.mNumNewObjects)
    {
        update_attached_sounds();
    }
}

void process_compressed_object_update(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    // Update the data counters
    // CF-CUT(STATS): gObjectData += getReceiveCompressedSize() or getReceiveSize()

    // Update the object...
    S32 old_num_objects = gObjectList.mNumNewObjects;
    gObjectList.processCompressedObjectUpdate(mesgsys, user_data, OUT_FULL_COMPRESSED);
    if (old_num_objects != gObjectList.mNumNewObjects)
    {
        update_attached_sounds();
    }
}

void process_cached_object_update(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    // Update the data counters
    // CF-CUT(STATS): gObjectData += getReceiveCompressedSize() or getReceiveSize()

    // Update the object...
    gObjectList.processCachedObjectUpdate(mesgsys, user_data, OUT_FULL_CACHED);
}


void process_terse_object_update_improved(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    // CF-CUT(STATS): gObjectData += getReceiveCompressedSize() or getReceiveSize()

    S32 old_num_objects = gObjectList.mNumNewObjects;
    gObjectList.processCompressedObjectUpdate(mesgsys, user_data, OUT_TERSE_IMPROVED);
    if (old_num_objects != gObjectList.mNumNewObjects)
    {
        update_attached_sounds();
    }
}

void process_kill_object(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED;

    LLUUID      id;

    U32 ip = mesgsys->getSenderIP();
    U32 port = mesgsys->getSenderPort();
    LLViewerRegion* regionp = NULL;
    {
        LLHost host(ip, port);
        regionp = LLWorld::getInstance()->getRegion(host);
    }

    bool delete_object = LLViewerRegion::sVOCacheCullingEnabled;
    S32 num_objects = mesgsys->getNumberOfBlocksFast(_PREHASH_ObjectData);
    for (S32 i = 0; i < num_objects; ++i)
    {
        U32 local_id;
        mesgsys->getU32Fast(_PREHASH_ObjectData, _PREHASH_ID, local_id, i);

        gObjectList.getUUIDFromLocal(id, local_id, ip, port);
        if (id == LLUUID::null)
        {
            LL_DEBUGS("Messaging") << "Unknown kill for local " << local_id << LL_ENDL;
            continue;
        }
        else
        {
            LL_DEBUGS("Messaging") << "Kill message for local " << local_id << LL_ENDL;
        }

        if (id == gAgentID)
        {
            // never kill our avatar
            continue;
        }

        LLViewerObject *objectp = gObjectList.findObject(id);
        if (objectp)
        {
            // <FS:Ansariel> FIRE-12004: Attachments getting lost on TP
            static LLCachedControl<bool> fsExperimentalLostAttachmentsFix(gSavedSettings, "FSExperimentalLostAttachmentsFix");
            static LLCachedControl<F32> fsExperimentalLostAttachmentsFixKillDelay(gSavedSettings, "FSExperimentalLostAttachmentsFixKillDelay");
            if (fsExperimentalLostAttachmentsFix &&
                isAgentAvatarValid() &&
                (gAgent.getTeleportState() != LLAgent::TELEPORT_NONE || gPostTeleportFinishKillObjectDelayTimer.getElapsedTimeF32() <= fsExperimentalLostAttachmentsFixKillDelay || gAgentAvatarp->isCrossingRegion()) &&
                (objectp->isAttachment() || objectp->isTempAttachment()) &&
                objectp->permYouOwner())
            {
                // Simply ignore the request and don't kill the object - this should work...

                std::string reason;
                if (gAgent.getTeleportState() != LLAgent::TELEPORT_NONE)
                {
                    reason = "tp";
                }
                else if (gAgentAvatarp->isCrossingRegion())
                {
                    reason = "crossing";
                }
                else
                {
                    reason = "timer";
                    gFSRefreshAttachmentsTimer.triggerRefresh();
                }
                std::string message = "Region \"" + regionp->getName() + "\" tried to kill attachment: " + objectp->getAttachmentItemName() + " (" + reason + ") - Agent region: \"" + gAgent.getRegion()->getName() + "\"";
                LL_WARNS("Messaging") << message << LL_ENDL;

                if (gSavedSettings.getBOOL("FSExperimentalLostAttachmentsFixReport"))
                {
                    // CF-CUT(UI): FSCommon::report_to_nearby_chat(message);
                }

                continue;
            }
            // </FS:Ansariel>

            // Display green bubble on kill
            // CF-CUT(GL): if (gShowObjectUpdates) gPipeline.addDebugBlip(objectp->getPositionAgent(), green); (debug kill blip)

            // Do the kill
            gObjectList.killObject(objectp);
        }

        if(delete_object && regionp)
        {
            regionp->killCacheEntry(local_id);
        }

        // We should remove the object from selection after it is marked dead by gObjectList to make LLToolGrab,
        // which is using the object, release the mouse capture correctly when the object dies.
        // See LLToolGrab::handleHoverActive() and LLToolGrab::handleHoverNonPhysical().
        LLSelectMgr::getInstance()->removeObjectFromSelections(id);

    }   // end for loop

    // CF-CUT(STATS): LLViewerStatsRecorder::instance().recordObjectKills(num_objects);
}

void process_avatar_appearance(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    LLUUID uuid;
    mesgsys->getUUIDFast(_PREHASH_Sender, _PREHASH_ID, uuid);

    LLVOAvatar* avatarp = (LLVOAvatar *)gObjectList.findObject(uuid);
    if (avatarp)
    {
        avatarp->processAvatarAppearance( mesgsys );
        return;
    }
    // The avatar object doesn't exist yet.
    // We will re-request its appearance data after it is created.
    LLVOAvatar::registerEarlyAppearance(uuid);
    LL_WARNS("Messaging") << "AvatarAppearance received for avatar " << uuid << " before object created" << LL_ENDL;
}

void process_avatar_animation(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    LLUUID  animation_id;
    LLUUID  uuid;
    S32     anim_sequence_id;
    LLVOAvatar *avatarp = NULL;

    mesgsys->getUUIDFast(_PREHASH_Sender, _PREHASH_ID, uuid);

    LLViewerObject *objp = gObjectList.findObject(uuid);
    if (objp)
    {
        avatarp =  objp->asAvatar();
    }

    if (!avatarp)
    {
        // no agent by this ID...error?
        if (!gSavedPerAccountSettings.getBOOL("FSRenderFriendsOnly")) // <FS:Ansariel> FIRE-32520: Prevent log spam when show friends only is enabled
            LL_WARNS("Messaging") << "Received animation state for unknown avatar " << uuid << LL_ENDL;
        return;
    }

    S32 num_blocks = mesgsys->getNumberOfBlocksFast(_PREHASH_AnimationList);
    S32 num_source_blocks = mesgsys->getNumberOfBlocksFast(_PREHASH_AnimationSourceList);

    LL_DEBUGS("Messaging", "Motion") << "Processing " << num_blocks << " Animations" << LL_ENDL;

    //clear animation flags
    avatarp->mSignaledAnimations.clear();

    if (avatarp->isSelf())
    {
        LLUUID object_id;

        for( S32 i = 0; i < num_blocks; i++ )
        {
            mesgsys->getUUIDFast(_PREHASH_AnimationList, _PREHASH_AnimID, animation_id, i);
            mesgsys->getS32Fast(_PREHASH_AnimationList, _PREHASH_AnimSequenceID, anim_sequence_id, i);

            // CF-CUT(MISC): <FS:Zi> Asset blacklist (FSAssetBlacklist: blacklisted animations are stopped with
            //               gAgent.sendAnimationRequest(animation_id, ANIM_REQUEST_STOP) and skipped)

            avatarp->mSignaledAnimations[animation_id] = anim_sequence_id;

            // *HACK: Disabling flying mode if it has been enabled shortly before the agent
            // stand up animation is signaled. In this case we don't get a signal to start
            // flying animation from server, the AGENT_CONTROL_FLY flag remains set but the
            // avatar does not play flying animation, so we switch flying mode off.
            // See LLAgent::setFlying(). This may cause "Stop Flying" button to blink.
            // See EXT-2781.
            if (animation_id == ANIM_AGENT_STANDUP && gAgent.getFlying())
            {
                gAgent.setFlying(false);
            }

            if (i < num_source_blocks)
            {
                mesgsys->getUUIDFast(_PREHASH_AnimationSourceList, _PREHASH_ObjectID, object_id, i);

                LLViewerObject* object = gObjectList.findObject(object_id);
                if (object)
                {
                    object->setFlagsWithoutUpdate(FLAGS_ANIM_SOURCE, true);

                    bool anim_found = false;
                    LLVOAvatar::AnimSourceIterator anim_it = avatarp->mAnimationSources.find(object_id);
                    for (;anim_it != avatarp->mAnimationSources.end(); ++anim_it)
                    {
                        if (anim_it->first != object_id)
                        {
                            // elements with the same key are always contiguous, bail if we went past the
                            // end of this object's animations
                            break;
                        }
                        if (anim_it->second == animation_id)
                        {
                            anim_found = true;
                            break;
                        }
                    }

                    if (!anim_found)
                    {
                        avatarp->mAnimationSources.insert(LLVOAvatar::AnimationSourceMap::value_type(object_id, animation_id));
                        // CF-CUT(UI): <FS:Zi> Animation Explorer (RecentAnimationList::addAnimation for the agent)
                    }
                }
                LL_DEBUGS("Messaging", "Motion") << "Anim sequence ID: " << anim_sequence_id
                                    << " Animation id: " << animation_id
                                    << " From block: " << object_id << LL_ENDL;
            }
            else
            {
                LL_DEBUGS("Messaging", "Motion") << "Anim sequence ID: " << anim_sequence_id
                                    << " Animation id: " << animation_id << LL_ENDL;
            }
        }
    }
    else
    {
        for( S32 i = 0; i < num_blocks; i++ )
        {
            mesgsys->getUUIDFast(_PREHASH_AnimationList, _PREHASH_AnimID, animation_id, i);
            mesgsys->getS32Fast(_PREHASH_AnimationList, _PREHASH_AnimSequenceID, anim_sequence_id, i);
            avatarp->mSignaledAnimations[animation_id] = anim_sequence_id;
        }
    }

    if (num_blocks)
    {
        avatarp->processAnimationStateChanges();
    }
}


void process_object_animation(LLMessageSystem *mesgsys, void **user_data)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_NETWORK;
    LLUUID  animation_id;
    LLUUID  uuid;
    S32     anim_sequence_id;

    mesgsys->getUUIDFast(_PREHASH_Sender, _PREHASH_ID, uuid);

    LL_DEBUGS("AnimatedObjectsNotify") << "Received animation state for object " << uuid << LL_ENDL;

    signaled_animation_map_t signaled_anims;
    S32 num_blocks = mesgsys->getNumberOfBlocksFast(_PREHASH_AnimationList);
    LL_DEBUGS("AnimatedObjectsNotify") << "processing object animation requests, num_blocks " << num_blocks << " uuid " << uuid << LL_ENDL;
    for( S32 i = 0; i < num_blocks; i++ )
    {
        mesgsys->getUUIDFast(_PREHASH_AnimationList, _PREHASH_AnimID, animation_id, i);
        mesgsys->getS32Fast(_PREHASH_AnimationList, _PREHASH_AnimSequenceID, anim_sequence_id, i);
        signaled_anims[animation_id] = anim_sequence_id;
        LL_DEBUGS("AnimatedObjectsNotify") << "added signaled_anims animation request for object "
                                    << uuid << " animation id " << animation_id << LL_ENDL;
    }
    LLObjectSignaledAnimationMap::instance().getMap()[uuid] = signaled_anims;

    LLViewerObject *objp = gObjectList.findObject(uuid);
    if (!objp || objp->isDead())
    {
        LL_DEBUGS("AnimatedObjectsNotify") << "Received animation state for unknown object " << uuid << LL_ENDL;
        return;
    }

    LLVOVolume *volp = dynamic_cast<LLVOVolume*>(objp);
    if (!volp)
    {
        LL_DEBUGS("AnimatedObjectsNotify") << "Received animation state for non-volume object " << uuid << LL_ENDL;
        return;
    }

    if (!volp->isAnimatedObject())
    {
        LL_DEBUGS("AnimatedObjectsNotify") << "Received animation state for non-animated object " << uuid << LL_ENDL;
        return;
    }

    volp->updateControlAvatar();
    LLControlAvatar *avatarp = volp->getControlAvatar();
    if (!avatarp)
    {
        LL_DEBUGS("AnimatedObjectsNotify") << "Received animation request for object with no control avatar, ignoring " << uuid << LL_ENDL;
        return;
    }

    if (!avatarp->mPlaying)
    {
        avatarp->mPlaying = true;
        //if (!avatarp->mRootVolp->isAnySelected())
        {
            avatarp->updateVolumeGeom();
            avatarp->mRootVolp->recursiveMarkForUpdate();
        }
    }

    avatarp->updateAnimations();
}

// <FS:Techwolf Lupindo> area search
// llviewermessage.cpp, verbatim but for the listeners that are not ported
void process_object_properties(LLMessageSystem *msg, void**user_data)
{
    // Send the result to the corresponding requesters.
    LLSelectMgr::processObjectProperties(msg, user_data);

    // CF-PORT-NEXT(UI): FSAreaSearch::processObjectProperties(msg) (area search floater)
    // CF-PORT-NEXT(UI): AnimationExplorer::requestNameCallback(msg) (animation explorer floater)
    // CF-PORT-NEXT(UI): PermissionsTracker::instance().objectPropertiesCallback(msg)
}
// </FS:Techwolf Lupindo> area search

// <FS:Ansariel> Anti spam
// llviewermessage.cpp, verbatim but for the anti-spam registry (not ported)
void process_object_properties_family(LLMessageSystem *msg, void**user_data)
{
    // Send the result to the corresponding requesters.
    LLSelectMgr::processObjectPropertiesFamily(msg, user_data);

    // libcrystalfrost (CF-DEVIATION): the renderer's description requests (cf_object_description.h)
    {
        LLUUID id;
        std::string desc;
        msg->getUUIDFast(_PREHASH_ObjectData, _PREHASH_ObjectID, id);
        msg->getStringFast(_PREHASH_ObjectData, _PREHASH_Description, desc);
        cf::object_description::onPropertiesFamily(id, desc);
    }

    // CF-PORT-NEXT(ANTISPAM): NACLAntiSpamRegistry::instance().processObjectPropertiesFamily(msg)
}
// </FS:Ansariel>

// llviewermessage.cpp, verbatim (restored with the right-click menus: sitting)
const F32 CAMERA_POSITION_THRESHOLD_SQUARED = 0.001f * 0.001f;

void process_camera_constraint(LLMessageSystem *mesgsys, void **user_data)
{
    //Freeing up the camera movement some more -KC
    if(gSavedSettings.getBOOL("FSIgnoreSimulatorCameraConstraints"))
        return;
    LLVector4 cameraCollidePlane;
    mesgsys->getVector4Fast(_PREHASH_CameraCollidePlane, _PREHASH_Plane, cameraCollidePlane);

    gAgentCamera.setCameraCollidePlane(cameraCollidePlane);
}

void near_sit_object(bool success, void *data)
{
    if (success)
    {
        // Send message to sit on object
        gMessageSystem->newMessageFast(_PREHASH_AgentSit);
        gMessageSystem->nextBlockFast(_PREHASH_AgentData);
        gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        gAgent.sendReliableMessage();
    }
}

//-------------------------------------------------------------------
// process_avatar_sit_response()
//-------------------------------------------------------------------
void process_avatar_sit_response(LLMessageSystem *mesgsys, void **user_data)
{
    LLVector3 sitPosition;
    LLQuaternion sitRotation;
    LLUUID sitObjectID;
    bool use_autopilot;
    mesgsys->getUUIDFast(_PREHASH_SitObject, _PREHASH_ID, sitObjectID);
    mesgsys->getBOOLFast(_PREHASH_SitTransform, _PREHASH_AutoPilot, use_autopilot);
    mesgsys->getVector3Fast(_PREHASH_SitTransform, _PREHASH_SitPosition, sitPosition);
    mesgsys->getQuatFast(_PREHASH_SitTransform, _PREHASH_SitRotation, sitRotation);
    LLVector3 camera_eye;
    mesgsys->getVector3Fast(_PREHASH_SitTransform, _PREHASH_CameraEyeOffset, camera_eye);
    LLVector3 camera_at;
    mesgsys->getVector3Fast(_PREHASH_SitTransform, _PREHASH_CameraAtOffset, camera_at);
    bool force_mouselook;
    mesgsys->getBOOLFast(_PREHASH_SitTransform, _PREHASH_ForceMouselook, force_mouselook);

    if (isAgentAvatarValid() && dist_vec_squared(camera_eye, camera_at) > CAMERA_POSITION_THRESHOLD_SQUARED)
    {
        gAgentCamera.setSitCamera(sitObjectID, camera_eye, camera_at);
    }

    gAgentCamera.setForceMouselook(force_mouselook);
    // Forcing turning off flying here to prevent flying after pressing "Stand"
    // to stand up from an object. See EXT-1655.
    gAgent.setFlying(false);

    LLViewerObject* object = gObjectList.findObject(sitObjectID);
    if (object)
    {
        LLVector3 sit_spot = object->getPositionAgent() + (sitPosition * object->getRotation());
        if (!use_autopilot || (isAgentAvatarValid() && gAgentAvatarp->isSitting() && gAgentAvatarp->getRoot() == object->getRoot()))
        {
            //we're already sitting on this object, so don't autopilot
        }
        else
        {
            gAgent.startAutoPilotGlobal(gAgent.getPosGlobalFromAgent(sit_spot), "Sit", &sitRotation, near_sit_object, NULL, 0.5f);
        }
    }
    else
    {
        LL_WARNS("Messaging") << "Received sit approval for unknown object " << sitObjectID << LL_ENDL;
    }
}

void process_clear_follow_cam_properties(LLMessageSystem *mesgsys, void **user_data)
{
    LLUUID      source_id;

    mesgsys->getUUIDFast(_PREHASH_ObjectData, _PREHASH_ObjectID, source_id);

    LLFollowCamMgr::getInstance()->removeFollowCamParams(source_id);
}

void process_set_follow_cam_properties(LLMessageSystem *mesgsys, void **user_data)
{
    S32         type;
    F32         value;
    bool        settingPosition = false;
    bool        settingFocus    = false;
    bool        settingFocusOffset = false;
    LLVector3   position;
    LLVector3   focus;
    LLVector3   focus_offset;

    LLUUID      source_id;

    mesgsys->getUUIDFast(_PREHASH_ObjectData, _PREHASH_ObjectID, source_id);

    LLViewerObject* objectp = gObjectList.findObject(source_id);
    if (objectp)
    {
        objectp->setFlagsWithoutUpdate(FLAGS_CAMERA_SOURCE, true);
    }

    S32 num_objects = mesgsys->getNumberOfBlocks("CameraProperty");
    for (S32 block_index = 0; block_index < num_objects; block_index++)
    {
        mesgsys->getS32("CameraProperty", "Type", type, block_index);
        mesgsys->getF32("CameraProperty", "Value", value, block_index);
        switch(type)
        {
        case FOLLOWCAM_PITCH:
            LLFollowCamMgr::getInstance()->setPitch(source_id, value);
            break;
        case FOLLOWCAM_FOCUS_OFFSET_X:
            focus_offset.mV[VX] = value;
            settingFocusOffset = true;
            break;
        case FOLLOWCAM_FOCUS_OFFSET_Y:
            focus_offset.mV[VY] = value;
            settingFocusOffset = true;
            break;
        case FOLLOWCAM_FOCUS_OFFSET_Z:
            focus_offset.mV[VZ] = value;
            settingFocusOffset = true;
            break;
        case FOLLOWCAM_POSITION_LAG:
            LLFollowCamMgr::getInstance()->setPositionLag(source_id, value);
            break;
        case FOLLOWCAM_FOCUS_LAG:
            LLFollowCamMgr::getInstance()->setFocusLag(source_id, value);
            break;
        case FOLLOWCAM_DISTANCE:
            LLFollowCamMgr::getInstance()->setDistance(source_id, value);
            break;
        case FOLLOWCAM_BEHINDNESS_ANGLE:
            LLFollowCamMgr::getInstance()->setBehindnessAngle(source_id, value);
            break;
        case FOLLOWCAM_BEHINDNESS_LAG:
            LLFollowCamMgr::getInstance()->setBehindnessLag(source_id, value);
            break;
        case FOLLOWCAM_POSITION_THRESHOLD:
            LLFollowCamMgr::getInstance()->setPositionThreshold(source_id, value);
            break;
        case FOLLOWCAM_FOCUS_THRESHOLD:
            LLFollowCamMgr::getInstance()->setFocusThreshold(source_id, value);
            break;
        case FOLLOWCAM_ACTIVE:
            //if 1, set using followcam,.
            LLFollowCamMgr::getInstance()->setCameraActive(source_id, value != 0.f);
            break;
        case FOLLOWCAM_POSITION_X:
            settingPosition = true;
            position.mV[ 0 ] = value;
            break;
        case FOLLOWCAM_POSITION_Y:
            settingPosition = true;
            position.mV[ 1 ] = value;
            break;
        case FOLLOWCAM_POSITION_Z:
            settingPosition = true;
            position.mV[ 2 ] = value;
            break;
        case FOLLOWCAM_FOCUS_X:
            settingFocus = true;
            focus.mV[ 0 ] = value;
            break;
        case FOLLOWCAM_FOCUS_Y:
            settingFocus = true;
            focus.mV[ 1 ] = value;
            break;
        case FOLLOWCAM_FOCUS_Z:
            settingFocus = true;
            focus.mV[ 2 ] = value;
            break;
        case FOLLOWCAM_POSITION_LOCKED:
            LLFollowCamMgr::getInstance()->setPositionLocked(source_id, value != 0.f);
            break;
        case FOLLOWCAM_FOCUS_LOCKED:
            LLFollowCamMgr::getInstance()->setFocusLocked(source_id, value != 0.f);
            break;

        default:
            break;
        }
    }

    if ( settingPosition )
    {
        LLFollowCamMgr::getInstance()->setPosition(source_id, position);
    }
    if ( settingFocus )
    {
        LLFollowCamMgr::getInstance()->setFocus(source_id, focus);
    }
    if ( settingFocusOffset )
    {
        LLFollowCamMgr::getInstance()->setFocusOffset(source_id, focus_offset);
    }
}

// llviewermessage.cpp, verbatim (restored with the preferences)
void process_user_info_reply(LLMessageSystem* msg, void**)
{
    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id);
    if(agent_id != gAgent.getID())
    {
        LL_WARNS("Messaging") << "process_user_info_reply - "
                << "wrong agent id." << LL_ENDL;
    }

    // <FS:Ansariel> Keep this for OpenSim
    bool im_via_email{ false };
    if (!LLGridManager::instance().isInSecondLife())
        msg->getBOOLFast(_PREHASH_UserData, _PREHASH_IMViaEMail, im_via_email);
    // </FS:Ansariel>
    std::string email;
    msg->getStringFast(_PREHASH_UserData, _PREHASH_EMail, email);
    std::string dir_visibility;
    msg->getString( "UserData", "DirectoryVisibility", dir_visibility);

    // For Message based user info information the is_verified is assumed to be false.
    // <FS:Ansariel> Show email address in preferences (FIRE-1071) and keep it for OpenSim
    //LLFloaterPreference::updateUserInfo(dir_visibility);
    LLFloaterPreference::updateUserInfo(dir_visibility, im_via_email, email); // Assume verified in OpenSim
    // </FS:Ansariel> Show email address in preferences (FIRE-1071)
    // CF-PORT-NEXT(UI): LLFloaterSnapshot::setAgentEmail(email); (the snapshot floater)
}
