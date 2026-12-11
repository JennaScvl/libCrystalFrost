/**
 * libcrystalfrost seam standing in for newview/llviewermessage.cpp: the functions
 * of it that are ported here (the rest are in port/fs_*_messages.cpp).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llviewermessage.h"
#include "llfriendcard.h"
#include "llenvironment.h"
#include "llinventorypanel.h"
#include "llinventorymodel.h"
#include "llinventoryobserver.h"
#include "llfolderview.h"
#include "llviewerfoldertype.h"
#include "llviewerregion.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llappviewer.h"
#include "llkeyboard.h"
#include "llmemory.h"
#include "llstartup.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "message.h"

extern bool gDebugClicks;

// llviewermessage.cpp, verbatim
const U8 AU_FLAGS_NONE              = 0x00;
const U8 AU_FLAGS_HIDETITLE         = 0x01;
const U8 AU_FLAGS_CLIENT_AUTOPILOT  = 0x02;

// llviewermessage.cpp, verbatim
void send_agent_update(bool force_send, bool send_reliable)
{
    LL_PROFILE_ZONE_SCOPED;
    // CF-CUT(GL): llassert(!gCubeSnapshot);

    LLAgent::ETeleportState tp_state = gAgent.getTeleportState();
    if (tp_state != LLAgent::TELEPORT_NONE
        && tp_state != LLAgent::TELEPORT_ARRIVING)
    {
        // We don't care if they want to send an agent update, they're not allowed
        // until the target simulator is ready to receive them
        // (e.g. after avatar_init_complete is received)
        return;
    }

    if (gAgent.getPhantom())
        return; //Don't want to do this while phantom

    if (LLAppViewer::instance()->logoutRequestSent())
    {
        // We have already requested to log out.  Don't send agent updates.
        return;
    }

    if (gAgent.getRegion() == nullptr || gDisconnected)
    {
        // no region to send update to
        return;
    }

    static F64          last_send_time = 0.0;
    static U32          last_control_flags = 0;
    static bool         control_flags_follow_up = false;
    static U8           last_render_state = 0;
    static U8           last_flags = AU_FLAGS_NONE;
    static LLQuaternion last_body_rot,
                        last_head_rot;
    static LLVector3    last_camera_pos_agent,
                        last_camera_at;

    // compute sec_since_last_send
    constexpr F64 MAX_AGENT_UPDATES_PER_SECOND = 125.0; // Value derived experimentally to avoid Input Delays with latest PBR-Capable Viewers when viewer FPS is highly volatile.
    constexpr F64 MIN_AGENT_UPDATES_PER_SECOND = 1.0; // keep-alive rate
    constexpr F64 MIN_AGENT_UPDATE_PERIOD = 1.0 / MAX_AGENT_UPDATES_PER_SECOND;
    constexpr F64 MAX_AGENT_UPDATE_PERIOD = 1.0 / MIN_AGENT_UPDATES_PER_SECOND;
    F64 now =  LLFrameTimer::getTotalSeconds();
    F64 sec_since_last_send = now - last_send_time;

    // If a modifier key is held down, turn off
    // LBUTTON and ML_LBUTTON so that using the camera (alt-key) doesn't
    // trigger a control event.
    U32 control_flags = gAgent.getControlFlags();
    MASK key_mask = gKeyboard->currentMask(true);
    if (key_mask & MASK_ALT || key_mask & MASK_CONTROL)
    {
        control_flags &= ~( AGENT_CONTROL_LBUTTON_DOWN |
                            AGENT_CONTROL_ML_LBUTTON_DOWN );
        control_flags |=    AGENT_CONTROL_LBUTTON_UP |
                            AGENT_CONTROL_ML_LBUTTON_UP ;
    }

    // any change in control_flags should be sent ASAP, so we fold that into force_send
    force_send = force_send || (control_flags != last_control_flags);

    if (! force_send && sec_since_last_send < MIN_AGENT_UPDATE_PERIOD)
    {
        // throttle less-important AgentUpdates
        return;
    }

    bool send_update = force_send || sec_since_last_send > MAX_AGENT_UPDATE_PERIOD;

    LLVector3 camera_pos_agent = gAgentCamera.getCameraPositionAgent(); // local to avatar's region
    LLVector3 camera_at = LLViewerCamera::getInstance()->getAtAxis();
    LLQuaternion body_rotation = gAgent.getFrameAgent().getQuaternion();
    LLQuaternion head_rotation = gAgent.getHeadRotation();
    U8 render_state = gAgent.getRenderState();

    U8 flags = AU_FLAGS_NONE;
    if (gAgent.isGroupTitleHidden())
    {
        flags |= AU_FLAGS_HIDETITLE;
    }
    if (gAgent.getAutoPilot())
    {
        flags |= AU_FLAGS_CLIENT_AUTOPILOT;
    }

    if (!send_update)
    {
        // check to see if anything changed
        // use a do-while-false to provide easy way to break out as soon as we find something changed
        do
        {
            // start with the easy evaluations and progress to more complicated

            // check render_state
            if (last_render_state != render_state)
            {
                send_update = true;
                break;
            }

            // check flags
            if (last_flags != flags)
            {
                send_update = true;
                break;
            }

            // example:
            // user taps crouch (control_flags 4128), viewer sends 4128 then immediately 0
            // server starts crouching motion but does not stop it, only once viewer sends 0
            // second time will server stop the motion. follow_up exists to make sure all
            // states like 'crouch' motion are properly cleared server side.
            //
            // P.S. Server probably shouldn't require a reminder to stop a motion,
            // but at the moment it does.
            if (control_flags_follow_up)
            {
                send_update = true;
                break;
            }

            // check translation
            constexpr F32 TRANSLATE_THRESHOLD = 0.01f;
            if ((last_camera_pos_agent - camera_pos_agent).magVec() > TRANSLATE_THRESHOLD)
            {
                send_update = true;
                break;
            }

            // check camera rotation
            // Note: we are using the sine small angle approximation trick here
            constexpr F32 RADIANS_PER_DEGREE = F_PI / 360.f;
            constexpr F32 CAMERA_AT_THRESHOLD = 0.2f * RADIANS_PER_DEGREE;
            if ((last_camera_at - camera_at).magVec() > CAMERA_AT_THRESHOLD)
            {
                send_update = true;
                break;
            }

            // check head rotation
            constexpr F64 MIN_HEAD_ROT_QDOT = 0.9997;    // ~= 2.5 degrees -- if its less than this we need to update head_rot
            constexpr F64 MAX_HEAD_ROT_QDOT = 0.99999;   // ~= 0.5 degrees -- if its greater than this then we consider it close enough

            if (fabs((F64)(dot(last_body_rot, body_rotation))) < MIN_HEAD_ROT_QDOT)
            {
                send_update = true;
                break;
            }

            F64 head_rot_qdot = fabs((F64)(dot(last_head_rot, head_rotation)));
            if (head_rot_qdot > MAX_HEAD_ROT_QDOT)
            {
                // close enough
                return;
            }
            else if (head_rot_qdot < MIN_HEAD_ROT_QDOT)
            {
                // way off
                send_update = true;
                break;
            }

            // Finally, if we get here then head_rot_qdot is somewhere between MIN_ and MAX_HEAD_ROT_QDOT

            // The head_rotation is sent for updating things like attached guns.
            // We only trigger a new update when head_rotation deviates beyond
            // some threshold from the last update, however this can break fine
            // adjustments when trying to aim an attached gun, so what we do here
            // (where we would normally skip sending an update when nothing has changed)
            // is linearly increase the min threshold until an update is sent.
            // Min threshold should update to MAX_HEAD_ROT_QDOT within THRESHOLD_GROWTH_PERIOD.
            constexpr F64 THRESHOLD_GROWTH_PERIOD = 0.5;
            constexpr F64 threshold_growth_per_sec = (MAX_HEAD_ROT_QDOT - MIN_HEAD_ROT_QDOT) / THRESHOLD_GROWTH_PERIOD;
            send_update = head_rot_qdot < MIN_HEAD_ROT_QDOT + sec_since_last_send * threshold_growth_per_sec;
        } while (false);
    }

    if (!send_update)
    {
        return;
    }

    // Build the message
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_AgentUpdate);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->addQuatFast(_PREHASH_BodyRotation, body_rotation);
    msg->addQuatFast(_PREHASH_HeadRotation, head_rotation);
    msg->addU8Fast(_PREHASH_State, render_state);
    msg->addU8Fast(_PREHASH_Flags, flags);

    msg->addVector3Fast(_PREHASH_CameraCenter, camera_pos_agent);
    msg->addVector3Fast(_PREHASH_CameraAtAxis, camera_at);
    msg->addVector3Fast(_PREHASH_CameraLeftAxis, LLViewerCamera::getInstance()->getLeftAxis());
    msg->addVector3Fast(_PREHASH_CameraUpAxis, LLViewerCamera::getInstance()->getUpAxis());

    static F32 last_draw_disatance_step = 1024;
    F32 memory_limited_draw_distance = gAgentCamera.mDrawDistance;
    const F32 mem_factor = LLMemory::getSystemMemoryBudgetFactor();
    // <FS:TJ> [FIRE-35748] Only enable the LL Draw Distance VRAM optimization when the setting is enabled
    static LLCachedControl<bool> use_vram_optimization(gSavedSettings, "FSDrawDistanceVRAMOptimization", false);
    //if (mem_factor > 1.f)
    if (use_vram_optimization && mem_factor > 1.f)
    // </FS:TJ>
    {
        // We are critically low on memory or recovering,
        // limit requested draw distance
        memory_limited_draw_distance = llmax(gAgentCamera.mDrawDistance / mem_factor, gAgentCamera.mDrawDistance / 2.f);
    }

    if (tp_state == LLAgent::TELEPORT_ARRIVING || LLStartUp::getStartupState() < STATE_MISC)
    {
        // Inform interest list, prioritize closer area.
        // Reason: currently server doesn't distance sort attachments, by restricting range
        // we reduce the number of attachments sent to the viewer, thus prioritizing
        // closer ones.
        // Todo: revise and remove once server gets distance sorting.
        last_draw_disatance_step = llmax((F32)(gAgentCamera.mDrawDistance / 2.f), 50.f);
        last_draw_disatance_step = llmin(last_draw_disatance_step, memory_limited_draw_distance);
        msg->addF32Fast(_PREHASH_Far, last_draw_disatance_step);
    }
    else if (last_draw_disatance_step < memory_limited_draw_distance)
    {
        static LLFrameTimer last_step_time;
        if (last_step_time.getElapsedTimeF32() > 1.f)
        {
            // gradually increase draw distance
            last_step_time.reset();
            F32 step = memory_limited_draw_distance * 0.1f;
            last_draw_disatance_step = llmin(last_draw_disatance_step + step, memory_limited_draw_distance);
        }
        msg->addF32Fast(_PREHASH_Far, last_draw_disatance_step);
    }
    else
    {
        last_draw_disatance_step = memory_limited_draw_distance;
        msg->addF32Fast(_PREHASH_Far, memory_limited_draw_distance);
    }

    msg->addU32Fast(_PREHASH_ControlFlags, control_flags);

    if (gDebugClicks)
    {
        if (control_flags & AGENT_CONTROL_LBUTTON_DOWN)
        {
            LL_INFOS("Messaging") << "AgentUpdate left button down" << LL_ENDL;
        }

        if (control_flags & AGENT_CONTROL_LBUTTON_UP)
        {
            LL_INFOS("Messaging") << "AgentUpdate left button up" << LL_ENDL;
        }
    }

    if (send_reliable)
    {
        gAgent.sendReliableMessage();
    }
    else
    {
        gAgent.sendMessage();
    }

    // remember last update data
    last_send_time = now;
    control_flags_follow_up = last_control_flags != control_flags;
    last_control_flags = control_flags;
    last_render_state = render_state;
    last_flags = flags;
    last_body_rot = body_rotation;
    last_head_rot = head_rotation;
    last_camera_pos_agent = camera_pos_agent;
    last_camera_at = camera_at;
}

// llviewermessage.cpp, verbatim: selecting the items dropped into an inventory folder (from the world, an object
// or the inbox; llinventorybridge.cpp)
bool highlight_offered_object(const LLUUID& obj_id)
{
    const LLInventoryObject* obj = gInventory.getObject(obj_id);
    if(!obj)
    {
        LL_WARNS("Messaging") << "Unable to show inventory item: " << obj_id << LL_ENDL;
        return false;
    }

    ////////////////////////////////////////////////////////////////////////////////
    // Don't highlight if it's in certain "quiet" folders which don't need UI
    // notification (e.g. trash, cof, lost-and-found).
    if(!gAgent.getAFK())
    {
        const LLViewerInventoryCategory *parent = gInventory.getFirstNondefaultParent(obj_id);
        if (parent)
        {
            const LLFolderType::EType parent_type = parent->getPreferredType();
            if (LLViewerFolderType::lookupIsQuietType(parent_type))
            {
                return false;
            }
        }
    }

    // CF-PORT-NEXT(LANDMARKS): a landmark the landmark creation floater (LLFloaterCreateLandmark, "add_landmark")
    // is showing is not highlighted; that floater is not ported.

    return true;
}

static void highlight_inventory_objects_in_panel(const std::vector<LLUUID>& items, LLInventoryPanel *inventory_panel)
{
    if (NULL == inventory_panel) return;

    for (std::vector<LLUUID>::const_iterator item_iter = items.begin();
        item_iter != items.end();
        ++item_iter)
    {
        const LLUUID& item_id = (*item_iter);
        if(!highlight_offered_object(item_id))
        {
            continue;
        }

        LLInventoryObject* item = gInventory.getObject(item_id);
        llassert(item);
        if (!item) {
            continue;
        }

        LL_DEBUGS("Inventory_Move") << "Highlighting inventory item: " << item->getName() << ", " << item_id  << LL_ENDL;
        LLFolderView* fv = inventory_panel->getRootFolder();
        if (fv)
        {
            LLFolderViewItem* fv_item = inventory_panel->getItemByID(item_id);
            if (fv_item)
            {
                LLFolderViewItem* fv_folder = fv_item->getParentFolder();
                if (fv_folder)
                {
                    // Parent folders can be different in case of 2 consecutive drag and drop
                    // operations when the second one is started before the first one completes.
                    LL_DEBUGS("Inventory_Move") << "Open folder: " << fv_folder->getName() << LL_ENDL;
                    fv_folder->setOpen(true);
                    if (fv_folder->isSelected())
                    {
                        fv->changeSelection(fv_folder, false);
                    }
                }
                fv->changeSelection(fv_item, true);
            }
        }
    }
}

// CF-PORT-NEXT(GROUPS): the JoinGroup notification functors (join_group_response()) are upstream here

//-----------------------------------------------------------------------------
// Instant Message
//-----------------------------------------------------------------------------
// <FS:Ansariel> Moved to header; needed in llimprocessing.cpp
//class LLOpenAgentOffer : public LLInventoryFetchItemsObserver
//{
//public:
//  LLOpenAgentOffer(const LLUUID& object_id,
//                   const std::string& from_name) :
//      LLInventoryFetchItemsObserver(object_id),
//      mFromName(from_name) {}
//  /*virtual*/ void startFetch()
//  {
//      for (uuid_vec_t::const_iterator it = mIDs.begin(); it < mIDs.end(); ++it)
//      {
//          LLViewerInventoryCategory* cat = gInventory.getCategory(*it);
//          if (cat)
//          {
//              mComplete.push_back((*it));
//          }
//      }
//      LLInventoryFetchItemsObserver::startFetch();
//  }
//  /*virtual*/ void done()
//  {
//      open_inventory_offer(mComplete, mFromName);
//      gInventory.removeObserver(this);
//      delete this;
//  }
//private:
//  std::string mFromName;
//};
// </FS:Ansariel>

/**
 * Class to observe adding of new items moved from the world to user's inventory to select them in inventory.
 *
 * We can't create it each time items are moved because "drop" event is sent separately for each
 * element even while multi-dragging. We have to have the only instance of the observer. See EXT-4347.
 */
class LLViewerInventoryMoveFromWorldObserver : public LLInventoryAddItemByAssetObserver
{
public:
    LLViewerInventoryMoveFromWorldObserver()
        : LLInventoryAddItemByAssetObserver()
    {

    }

    void setMoveIntoFolderID(const LLUUID& into_folder_uuid) {mMoveIntoFolderID = into_folder_uuid; }

private:
    /*virtual */void onAssetAdded(const LLUUID& asset_id)
    {
        // Store active Inventory panel.
        if (LLInventoryPanel::getActiveInventoryPanel())
        {
            mActivePanel = LLInventoryPanel::getActiveInventoryPanel()->getHandle();
        }

        // Store selected items (without destination folder)
        mSelectedItems.clear();
        if (LLInventoryPanel::getActiveInventoryPanel())
        {
            std::set<LLFolderViewItem*> selection =    LLInventoryPanel::getActiveInventoryPanel()->getRootFolder()->getSelectionList();
            for (std::set<LLFolderViewItem*>::iterator it = selection.begin(),    end_it = selection.end();
                it != end_it;
                ++it)
            {
                mSelectedItems.insert(static_cast<LLFolderViewModelItemInventory*>((*it)->getViewModelItem())->getUUID());
            }
        }
        mSelectedItems.erase(mMoveIntoFolderID);
    }

    /**
     * Selects added inventory items watched by their Asset UUIDs if selection was not changed since
     * all items were started to watch (dropped into a folder).
     */
    void done()
    {
        LLInventoryPanel* active_panel = dynamic_cast<LLInventoryPanel*>(mActivePanel.get());

        // if selection is not changed since watch started lets hightlight new items.
        if (active_panel && !isSelectionChanged())
        {
            LL_DEBUGS("Inventory_Move") << "Selecting new items..." << LL_ENDL;
            active_panel->clearSelection();
            highlight_inventory_objects_in_panel(mAddedItems, active_panel);
        }
    }

    /**
     * Returns true if selected inventory items were changed since moved inventory items were started to watch.
     */
    bool isSelectionChanged()
    {
        LLInventoryPanel* active_panel = LLInventoryPanel::getActiveInventoryPanel();

        if (NULL == active_panel)
        {
            return true;
        }

        // get selected items (without destination folder)
        selected_items_t selected_items;

        std::set<LLFolderViewItem*> selection = active_panel->getRootFolder()->getSelectionList();
        for (std::set<LLFolderViewItem*>::iterator it = selection.begin(),    end_it = selection.end();
            it != end_it;
            ++it)
        {
            selected_items.insert(static_cast<LLFolderViewModelItemInventory*>((*it)->getViewModelItem())->getUUID());
        }
        selected_items.erase(mMoveIntoFolderID);

        // compare stored & current sets of selected items
        selected_items_t different_items;
        std::set_symmetric_difference(mSelectedItems.begin(), mSelectedItems.end(),
            selected_items.begin(), selected_items.end(), std::inserter(different_items, different_items.begin()));

        LL_DEBUGS("Inventory_Move") << "Selected firstly: " << mSelectedItems.size()
            << ", now: " << selected_items.size() << ", difference: " << different_items.size() << LL_ENDL;

        return different_items.size() > 0;
    }

    LLHandle<LLPanel> mActivePanel;
    typedef std::set<LLUUID> selected_items_t;
    selected_items_t mSelectedItems;

    /**
     * UUID of FolderViewFolder into which watched items are moved.
     *
     * Destination FolderViewFolder becomes selected while mouse hovering (when dragged items are dropped).
     *
     * If mouse is moved out it set unselected and number of selected items is changed
     * even if selected items in Inventory stay the same.
     * So, it is used to update stored selection list.
     *
     * @see onAssetAdded()
     * @see isSelectionChanged()
     */
    LLUUID mMoveIntoFolderID;
};

LLViewerInventoryMoveFromWorldObserver* gInventoryMoveObserver = NULL;

// llviewermessage.cpp lines 1157-1218 and 1247, verbatim: the task offer observer (LLOpenTaskGroupOffer, between
// them upstream, is in port/cf_im_messages.cpp)
class LLOpenTaskOffer : public LLInventoryAddedObserver
{
protected:
    /*virtual*/ void done()
    {
        uuid_vec_t added;
        for(uuid_set_t::const_iterator it = gInventory.getAddedIDs().begin(); it != gInventory.getAddedIDs().end(); ++it)
        {
            added.push_back(*it);
        }
        for (uuid_vec_t::iterator it = added.begin(); it != added.end();)
        {
            const LLUUID& item_uuid = *it;
            bool was_moved = false;
            LLInventoryObject* added_object = gInventory.getObject(item_uuid);
            if (added_object)
            {
                // cast to item to get Asset UUID
                LLInventoryItem* added_item = dynamic_cast<LLInventoryItem*>(added_object);
                if (added_item)
                {
                    const LLUUID& asset_uuid = added_item->getAssetUUID();
                    if (gInventoryMoveObserver->isAssetWatched(asset_uuid))
                    {
                        LL_DEBUGS("Inventory_Move") << "Found asset UUID: " << asset_uuid << LL_ENDL;
                        was_moved = true;
                    }
                    // <FS:Ansariel> We might end up here if LLFriendCardsManager tries to sync the friend cards at login
                    //               and that might pop up the inventory window for extra annoyance -> silence this!
                    else if (added_item->getActualType() == LLAssetType::AT_CALLINGCARD)
                    {
                        if (LLFriendCardsManager::instance().isAvatarDataStored(added_item->getCreatorUUID()))
                        {
                            LL_DEBUGS("FriendCard") << "Skipping added calling card from friend cards sync: " << added_item->getCreatorUUID().asString() << LL_ENDL;
                            was_moved = true;
                        }
                    }
                    // </FS:Ansariel>
                }
            }

            if (was_moved)
            {
                it = added.erase(it);
            }
            else ++it;
        }

        // <FS:Ansariel> Moved check out of check_offer_throttle
        //open_inventory_offer(added, "");
        if (gSavedSettings.getBOOL("ShowNewInventory"))
        {
            open_inventory_offer(added, "");
        }
        else if (!added.empty() && gSavedSettings.getBOOL("ShowInInventory") && highlight_offered_object(added.back()))
        {
            LLInventoryPanel::openInventoryPanelAndSetSelection(true, added.back());
        }
        // </FS:Ansariel>
    }
 };

LLOpenTaskOffer* gNewInventoryObserver=NULL;


// llviewermessage.cpp, verbatim apart from the marked cut
void start_new_inventory_observer()
{
    if (!gNewInventoryObserver) //task offer observer
    {
        // Observer is deleted by gInventory
        gNewInventoryObserver = new LLOpenTaskOffer;
        gInventory.addObserver(gNewInventoryObserver);
    }

    if (!gInventoryMoveObserver) //inventory move from the world observer
    {
        // Observer is deleted by gInventory
        gInventoryMoveObserver = new LLViewerInventoryMoveFromWorldObserver;
        gInventory.addObserver(gInventoryMoveObserver);
    }

    // CF-CUT(UI): the new inventory hint observer (LLNewInventoryHintObserver: LLFirstUse::newInventory())
}

void set_dad_inventory_item(LLInventoryItem* inv_item, const LLUUID& into_folder_uuid)
{
    start_new_inventory_observer();

    gInventoryMoveObserver->setMoveIntoFolderID(into_folder_uuid);
    gInventoryMoveObserver->watchAsset(inv_item->getAssetUUID());
}


/**
 * Class to observe moving of items and to select them in inventory.
 *
 * Used currently for dragging from inbox to regular inventory folders
 */

class LLViewerInventoryMoveObserver : public LLInventoryObserver
{
public:

    LLViewerInventoryMoveObserver(const LLUUID& object_id)
        : LLInventoryObserver()
        , mObjectID(object_id)
    {
        if (LLInventoryPanel::getActiveInventoryPanel())
        {
            mActivePanel = LLInventoryPanel::getActiveInventoryPanel()->getHandle();
        }
    }

    virtual ~LLViewerInventoryMoveObserver() {}
    virtual void changed(U32 mask);

private:
    LLUUID mObjectID;
    LLHandle<LLPanel> mActivePanel;

};

void LLViewerInventoryMoveObserver::changed(U32 mask)
{
    LLInventoryPanel* active_panel = dynamic_cast<LLInventoryPanel*>(mActivePanel.get());

    if (NULL == active_panel)
    {
        gInventory.removeObserver(this);
        return;
    }

    if((mask & (LLInventoryObserver::STRUCTURE)) != 0)
    {
        const std::set<LLUUID>& changed_items = gInventory.getChangedIDs();

        std::set<LLUUID>::const_iterator id_it = changed_items.begin();
        std::set<LLUUID>::const_iterator id_end = changed_items.end();
        for (;id_it != id_end; ++id_it)
        {
            if ((*id_it) == mObjectID)
            {
                active_panel->clearSelection();
                std::vector<LLUUID> items;
                items.push_back(mObjectID);
                highlight_inventory_objects_in_panel(items, active_panel);
                active_panel->getRootFolder()->scrollToShowSelection();

                gInventory.removeObserver(this);
                break;
            }
        }
    }
}

void set_dad_inbox_object(const LLUUID& object_id)
{
    LLViewerInventoryMoveObserver* move_observer = new LLViewerInventoryMoveObserver(object_id);
    gInventory.addObserver(move_observer);
}

// llviewermessage.cpp, verbatim (the inventory's sound "Play")
void send_sound_trigger(const LLUUID& sound_id, F32 gain)
{
    if (sound_id.isNull() || gAgent.getRegion() == NULL)
    {
        // disconnected agent or zero guids don't get sent (no sound)
        return;
    }

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_SoundTrigger);
    msg->nextBlockFast(_PREHASH_SoundData);
    msg->addUUIDFast(_PREHASH_SoundID, sound_id);
    // Client untrusted, ids set on sim
    msg->addUUIDFast(_PREHASH_OwnerID, LLUUID::null );
    msg->addUUIDFast(_PREHASH_ObjectID, LLUUID::null );
    msg->addUUIDFast(_PREHASH_ParentID, LLUUID::null );

    msg->addU64Fast(_PREHASH_Handle, gAgent.getRegion()->getHandle());

    LLVector3 position = gAgent.getPositionAgent();
    msg->addVector3Fast(_PREHASH_Position, position);
    msg->addF32Fast(_PREHASH_Gain, gain);

    gAgent.sendMessage();
}

// llviewermessage.cpp, verbatim
void process_time_synch(LLMessageSystem *mesgsys, void **user_data)
{
    LLVector3 sun_direction;
    LLVector3 moon_direction;
    LLVector3 sun_ang_velocity;
    F32 phase;
    U64 space_time_usec;

    U32 seconds_per_day;
    U32 seconds_per_year;

    // "SimulatorViewerTimeMessage"
    mesgsys->getU64Fast(_PREHASH_TimeInfo, _PREHASH_UsecSinceStart, space_time_usec);
    mesgsys->getU32Fast(_PREHASH_TimeInfo, _PREHASH_SecPerDay, seconds_per_day);
    mesgsys->getU32Fast(_PREHASH_TimeInfo, _PREHASH_SecPerYear, seconds_per_year);

    // This should eventually be moved to an "UpdateHeavenlyBodies" message
    mesgsys->getF32Fast(_PREHASH_TimeInfo, _PREHASH_SunPhase, phase);
    mesgsys->getVector3Fast(_PREHASH_TimeInfo, _PREHASH_SunDirection, sun_direction);
    mesgsys->getVector3Fast(_PREHASH_TimeInfo, _PREHASH_SunAngVelocity, sun_ang_velocity);

    // CF-CUT(MISC): LLWorld::getInstance()->setSpaceTimeUSec(space_time_usec); (nothing reads the space server time)

    LL_DEBUGS("ENVIRONMENT") << "Sun phase: " << phase << " rad = " << fmodf(phase / F_TWO_PI + 0.25f, 1.f) * 24.f << " h" << LL_ENDL;

    F32 region_phase = LLEnvironment::instance().getRegionProgress();
    if (region_phase >= 0.0f)
    {
        F32 adjusted_phase = fmodf(phase / F_TWO_PI + 0.25f, 1.f);
        F32 delta_phase = adjusted_phase - region_phase;

        LL_DEBUGS("ENVIRONMENT") << "adjusted phase = " << adjusted_phase << " local phase = " << region_phase << " delta = " << delta_phase << LL_ENDL;

        if (!LLEnvironment::instance().isExtendedEnvironmentEnabled() && (fabs(delta_phase) > 0.125))
        {
            LL_INFOS("ENVIRONMENT") << "Adjusting environment to match region. adjustment=" << delta_phase << LL_ENDL;
            LLEnvironment::instance().adjustRegionOffset(delta_phase);
        }
    }

    /* We decode these parts of the message but ignore them
        as the real values are provided elsewhere. */
    (void)sun_direction, (void)moon_direction, (void)phase;
}

