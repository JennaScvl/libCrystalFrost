/*
 * libcrystalfrost - the generic message API (API 65): template messages as JSON for the client.
 *
 * The client (the C# teleport service in unity/Runtime/Teleport) can take over a template message from the library:
 * cf_msg_subscribe(name) swaps that message's handler func for forwardHandler(), which serializes the message into
 * the poll queue (cf_msg_poll). UDP and event-queue delivery alike reach the template handler (the event queue goes
 * through LLMessageSystem::dispatch / callHandler), so both are caught. cf_msg_send builds an outbound message by its
 * template on the library thread.
 *
 * Native handlers that keep a message but hand part of it to the client (llimprocessing.cpp's lure dialogs) call
 * forward() / forwardBlocks() with an extra "cf" object of native state.
 *
 * Threads: subscribe / send / enqueueOp / poll are callable from any thread and never block (cf::MpscList). poll()
 * has ONE consumer thread at a time. init / tick / forward run on the library thread.
 *
 * Ordering: cf_msg_send and cf_teleport_op share one queue, so the client's ops and messages run in the order it
 * made them (Firestorm's call order).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>

#include "cf_mpsc.h"
#include "stdtypes.h"

class LLMessageSystem;
class LLSD;
class LLUUID;
class LLVector3;
class LLHost;

namespace boost { namespace json { class object; } }

namespace cf
{
    // A lock-free hand-off of JSON strings to one consumer thread, with the C API's poll rules: the next item's
    // length, 0 for none, or -needed (the item is kept) when the buffer is too small.
    class PollQueue
    {
    public:
        explicit PollQueue(const char* name, size_t cap = 8192) : mName(name), mCap(cap) {}

        // any thread
        void push(std::string&& json);
        // the one consumer thread
        int32_t poll(char* buffer, int32_t capacity);

    private:
        MpscList<std::string>   mList;
        std::deque<std::string> mPending;   // consumer only
        const char*             mName;
        size_t                  mCap;
    };

    namespace msgapi
    {
        // ---- library thread ----

        // After start_messaging_system(): parses the same message_template.msg for the serializer (the message
        // system keeps its templates private).
        void init(const std::string& template_file);
        // Once per library frame: applies subscriptions (re-applied every frame, so a handler registration made
        // after a subscription does not take the message back), then runs the queued sends and ops in order.
        void tick();
        // The op handler (client/cf_teleport_bridge.cpp) the queued cf_teleport_op JSON goes to.
        void setOpHandler(std::function<void(const std::string& json)> handler);

        // Inside a message handler: serializes the CURRENT message into the poll queue. extras (an LLSD map, may be
        // undefined) becomes the "cf" object.
        void forward(LLMessageSystem* msg, const LLSD& extras);
        // The same JSON shape built by the caller (a message that did not arrive through the message system, e.g.
        // an offline IM): "blocks" is {"Block":[{"Var":value,...}]} already encoded as the API encodes it.
        void forwardBlocks(const std::string& name, const std::string& sender, boost::json::object&& blocks,
                           const LLSD& extras);

        // An ImprovedInstantMessage that did not arrive as a message (the offline IMs: LLIMProcessing's
        // requestOfflineMessagesCoro), in the shape forward() gives the live one.
        void forwardInstantMessage(const LLUUID& from_id, bool from_group, const LLUUID& to_id, U8 offline, U8 dialog,
                                   const LLUUID& session_id, U32 timestamp, const std::string& from_name,
                                   const std::string& message, U32 parent_estate_id, const LLUUID& region_id,
                                   const LLVector3& position, const U8* binary_bucket, S32 binary_bucket_size,
                                   const LLHost& sender, const LLSD& extras);

        // Marks "the current message is live" for code below a handler (process_improved_im), so forward() is only
        // used where the message system holds the message. Library thread.
        struct LiveMessageScope
        {
            LiveMessageScope();
            ~LiveMessageScope();
        };
        bool inLiveMessage();

        // Whether the client subscribed to this message (library thread).
        bool isSubscribed(const std::string& name);

        // The handler a subscription installs; and the one the session registers for a message the library no
        // longer handles itself (logs that the client has not subscribed).
        void forwardHandler(LLMessageSystem* msg, void** user_data);
        void unclaimedHandler(LLMessageSystem* msg, void** user_data);

        // ---- any thread (the C API) ----
        void    subscribe(const char* message_name);
        int32_t poll(char* buffer, int32_t capacity);
        void    send(const char* json);
        void    enqueueOp(const char* json);
    }
}
