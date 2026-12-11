/**
 * libcrystalfrost seam standing in for newview/llviewermessage.h.
 *
 * Declares the chat functions ported in port/cf_chat_messages.cpp and the
 * object message handlers ported (verbatim minus cuts)
 * in port/cf_object_messages.cpp. Firestorm registers them in
 * llstartup.cpp register_viewer_callbacks():
 *   msg->setHandlerFuncFast(_PREHASH_ObjectUpdate,                process_object_update);
 *   msg->setHandlerFuncFast(_PREHASH_ObjectUpdateCompressed,      process_compressed_object_update);
 *   msg->setHandlerFuncFast(_PREHASH_ObjectUpdateCached,          process_cached_object_update);
 *   msg->setHandlerFuncFast(_PREHASH_ImprovedTerseObjectUpdate,   process_terse_object_update_improved);
 *   msg->setHandlerFunc("KillObject",                              process_kill_object, NULL);
 *   msg->setHandlerFuncFast(_PREHASH_AvatarAnimation,             process_avatar_animation);
 *   msg->setHandlerFuncFast(_PREHASH_ObjectAnimation,             process_object_animation);
 *   msg->setHandlerFuncFast(_PREHASH_AvatarAppearance,            process_avatar_appearance);
 * client/cf_session.cpp registers them the same way.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERMESSAGE_H
#define LL_LLVIEWERMESSAGE_H

#include "llassettype.h"
#include "llhost.h"
#include "llinstantmessage.h"
#include "lluuid.h"
#include "llinventorymodel.h" // <FS:Ansariel> For LLOpenAgentOffer
#include "llinventoryobserver.h" // <FS:Ansariel> For LLOpenAgentOffer
#include "llnotifications.h"      // LLNotificationResponderInterface
#include "lltransactiontypes.h"   // TRANS_GIFT (give_money)

#include <string>

class LLMessageSystem;

void process_object_update(LLMessageSystem *mesgsys, void **user_data);
void process_time_synch(LLMessageSystem *mesgsys, void **user_data);  // llviewermessage.cpp, verbatim
void process_compressed_object_update(LLMessageSystem *mesgsys, void **user_data);
void process_cached_object_update(LLMessageSystem *mesgsys, void **user_data);
void process_terse_object_update_improved(LLMessageSystem *mesgsys, void **user_data);
void process_kill_object(LLMessageSystem *mesgsys, void **user_data);
void process_avatar_animation(LLMessageSystem *mesgsys, void **user_data);
void process_object_animation(LLMessageSystem *mesgsys, void **user_data);
void process_avatar_appearance(LLMessageSystem *mesgsys, void **user_data);
// llviewermessage.h, verbatim (<FS:Techwolf Lupindo> area search, <FS:Ansariel> Anti spam)
void process_object_properties(LLMessageSystem *msg, void**user_data);
void process_object_properties_family(LLMessageSystem *msg, void**user_data);
// llviewermessage.h, verbatim
void process_camera_constraint(LLMessageSystem *mesgsys, void **user_data);
void process_user_info_reply(LLMessageSystem* msg, void**);
void process_avatar_sit_response(LLMessageSystem *mesgsys, void **user_data);
void process_set_follow_cam_properties(LLMessageSystem *mesgsys, void **user_data);
void process_clear_follow_cam_properties(LLMessageSystem *mesgsys, void **user_data);

// llviewermessage.h, verbatim (port/cf_sound_messages.cpp)
void process_sound_trigger(LLMessageSystem *mesgsys, void **user_data);
void process_preload_sound(LLMessageSystem *mesgsys, void **user_data);
void process_attached_sound(LLMessageSystem *mesgsys, void **user_data);
void process_attached_sound_gain_change(LLMessageSystem *mesgsys, void **user_data);
// llviewermessage.cpp: the sounds that arrived before their objects (port/cf_sound_messages.cpp)
void update_attached_sounds();
void clear_expired_postponed_sounds();

// llviewermessage.h, verbatim (port/cf_chat_messages.cpp)
void process_chat_from_simulator(LLMessageSystem *mesgsys, void **user_data);

// port/cf_script_messages.cpp: the script interaction handlers, verbatim
void process_script_question(LLMessageSystem *msg, void **user_data);
void process_script_dialog(LLMessageSystem* msg, void**);
void process_load_url(LLMessageSystem* msg, void**);

// port/cf_money_messages.cpp: the L$ functions, verbatim (llviewermessage.h)
class LLViewerRegion;
void give_money(const LLUUID& uuid, LLViewerRegion* region, S32 amount, bool is_group = false,
                S32 trx_type = TRANS_GIFT, const std::string& desc = LLStringUtil::null);
void process_money_balance_reply(LLMessageSystem* msg, void**);
void send_improved_im(const LLUUID& to_id,
                    const std::string& name,
                    const std::string& message,
                    U8 offline = IM_ONLINE,
                    EInstantMessage dialog = IM_NOTHING_SPECIAL,
                    const LLUUID& id = LLUUID::null,
                    U32 timestamp = NO_TIMESTAMP,
                    const U8* binary_bucket = (U8*)EMPTY_BINARY_BUCKET,
                    S32 binary_bucket_size = EMPTY_BINARY_BUCKET_SIZE);

// llviewermessage.h, verbatim (port/cf_im_messages.cpp)
enum InventoryOfferResponse
{
    IOR_ACCEPT,
    IOR_DECLINE,
    IOR_MUTE,
    IOR_SHOW,
    // <FS:Ansariel> FIRE-3832: Silent accept/decline of inventory offers
    IOR_ACCEPT_SILENT,
    IOR_DECLINE_SILENT,
    IOR_SHOW_SILENT
    // </FS:Ansariel>
};

void process_improved_im(LLMessageSystem *msg, void **user_data);
void send_simple_im(const LLUUID& to_id,
                    const std::string& message,
                    EInstantMessage dialog = IM_NOTHING_SPECIAL,
                    const LLUUID& id = LLUUID::null);

void send_group_notice(const LLUUID& group_id,
                       const std::string& subject,
                       const std::string& message,
                       const LLInventoryItem* item);

void send_do_not_disturb_message (LLMessageSystem* msg, const LLUUID& from_id, const LLUUID& session_id = LLUUID::null);
void send_rejecting_tp_offers_message (LLMessageSystem* msg, const LLUUID& from_id, const LLUUID& session_id = LLUUID::null); // <FS:PP> FIRE-1245: Option to block/reject teleport offers
void send_rejecting_friendship_requests_message (LLMessageSystem* msg, const LLUUID& from_id, const LLUUID& session_id = LLUUID::null); // <FS:PP> FIRE-15233: Automatic friendship request refusal
void handle_lure(const LLUUID& invitee);
void handle_lure(const uuid_vec_t& ids);

// method to format the time.
std::string formatted_time(const time_t& the_time);

// calling cards
void process_offer_callingcard(LLMessageSystem* msg, void**);
void process_accept_callingcard(LLMessageSystem* msg, void**);
void process_decline_callingcard(LLMessageSystem* msg, void**);

void start_new_inventory_observer();
// llviewermessage.h, verbatim
// Returns true if item is not in certain "quiet" folder which don't need UI
// notification (e.g. trash, cof, lost-and-found) and agent is not AFK, false otherwise.
// Returns false if item is not found.
bool highlight_offered_object(const LLUUID& obj_id);
// <FS:Ansariel> FIRE-15886
//void open_inventory_offer(const uuid_vec_t& items, const std::string& from_name);
void open_inventory_offer(const uuid_vec_t& items, const std::string& from_name, bool from_agent_manual = false);

class LLOfferInfo : public LLNotificationResponderInterface
{
public:
    LLOfferInfo();
    LLOfferInfo(const LLSD& sd);

    LLOfferInfo(const LLOfferInfo& info);

    void forceResponse(InventoryOfferResponse response);

    static std::string mResponderType;
    EInstantMessage mIM;
    LLUUID mFromID;
    bool mFromGroup;
    bool mFromObject;
    LLUUID mTransactionID;
    LLUUID mFolderID;
    LLUUID mObjectID;
    LLAssetType::EType mType;
    std::string mFromName;
    std::string mDesc;
    LLHost mHost;
    bool mPersist;

    // LLNotificationResponderInterface implementation
    /*virtual*/ LLSD asLLSD();
    /*virtual*/ void fromLLSD(const LLSD& params);
    /*virtual*/ void handleRespond(const LLSD& notification, const LLSD& response);

    void send_auto_receive_response() { sendReceiveResponse(true, mFolderID); }
    // <FS:Ansariel> Optional V1-like inventory accept messages
    void send_decline_response(void);

    // TODO - replace all references with handleRespond()
    bool inventory_offer_callback(const LLSD& notification, const LLSD& response);
    bool inventory_task_offer_callback(const LLSD& notification, const LLSD& response);

private:

    void initRespondFunctionMap();
    std::string getSanitizedDescription();
    void sendReceiveResponse(bool accept, const LLUUID &destination_folder_id);

    typedef std::function<bool (const LLSD&, const LLSD&)> respond_function_t;
    typedef std::map<std::string, respond_function_t> respond_function_map_t;

    respond_function_map_t mRespondFunctions;
};

// <FS:Ansariel> Moved from source; needed in llimprocessing.cpp
class LLOpenAgentOffer : public LLInventoryFetchItemsObserver
{
public:
    LLOpenAgentOffer(const LLUUID& object_id,
                     const std::string& from_name,
                     bool is_manuelly_accepted) :
        LLInventoryFetchItemsObserver(object_id),
        mFromName(from_name),
        mIsManuallyAccepted(is_manuelly_accepted) {}
    /*virtual*/ void startFetch()
    {
        for (uuid_vec_t::const_iterator it = mIDs.begin(); it < mIDs.end(); ++it)
        {
            LLViewerInventoryCategory* cat = gInventory.getCategory(*it);
            if (cat)
            {
                mComplete.push_back((*it));
            }
        }
        LLInventoryFetchItemsObserver::startFetch();
    }
    /*virtual*/ void done()
    {
        // <FS:Ansariel> FIRE-3234: Don't need a check for ShowNewInventory here;
        // This only gets called if the user explicity clicks "Show" or
        // AutoAcceptNewInventory and ShowNewInventory are true.
        //open_inventory_offer(mComplete, mFromName);
        open_inventory_offer(mComplete, mFromName, mIsManuallyAccepted);
        gInventory.removeObserver(this);
        delete this;
    }
private:
    std::string mFromName;
    bool        mIsManuallyAccepted;
};
// </FS:Ansariel>

void process_feature_disabled_message(LLMessageSystem* msg, void**);
void fs_report_region_restart_to_channel(S32 seconds); // <FS:PP> Announce region restart to a defined chat channel

// llviewermessage.cpp: the session sends AgentUpdate (client/cf_session.cpp)
void send_agent_update(bool force_send, bool send_reliable = false);

// llviewermessage.h, verbatim: the teleport and region crossing handlers (port/cf_teleport_messages.cpp), registered
// by client/cf_session.cpp as llstartup.cpp register_viewer_callbacks() does
// CF-CUT(TELEPORT-CS): moved to C# (unity/Runtime/Teleport/TeleportMessages.cs): process_teleport_start,
// process_teleport_progress, process_teleport_failed, process_teleport_finish, process_teleport_local
void process_agent_movement_complete(LLMessageSystem* msg, void**);
void process_crossed_region(LLMessageSystem* msg, void**);
void send_complete_agent_movement(const LLHost& sim_host);

// llviewermessage.h, verbatim
class LLViewerMessage : public  LLSingleton<LLViewerMessage>
{
    LLSINGLETON_EMPTY_CTOR(LLViewerMessage);
public:
    typedef std::function<void()> teleport_started_callback_t;
    typedef boost::signals2::signal<void()> teleport_started_signal_t;
    boost::signals2::connection setTeleportStartedCallback(teleport_started_callback_t cb);

    teleport_started_signal_t   mTeleportStartedSignal;
};

class LLInventoryItem;

// llviewermessage.h, verbatim
void set_dad_inventory_item(LLInventoryItem* inv_item, const LLUUID& into_folder_uuid);
void set_dad_inbox_object(const LLUUID& object_id);
void send_sound_trigger(const LLUUID& sound_id, F32 gain);

#endif // LL_LLVIEWERMESSAGE_H
