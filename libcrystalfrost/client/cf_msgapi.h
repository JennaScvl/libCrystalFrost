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
    class PollQueue
    {
    public:
        explicit PollQueue(const char* name, size_t cap = 8192) : mName(name), mCap(cap) {}

        void push(std::string&& json);
        int32_t poll(char* buffer, int32_t capacity);

    private:
        MpscList<std::string>   mList;
        std::deque<std::string> mPending;
        const char*             mName;
        size_t                  mCap;
    };

    namespace msgapi
    {

        void init(const std::string& template_file);
        void tick();
        void setOpHandler(std::function<void(const std::string& json)> handler);

        void forward(LLMessageSystem* msg, const LLSD& extras);
        void forwardBlocks(const std::string& name, const std::string& sender, boost::json::object&& blocks,
                           const LLSD& extras);

        void forwardInstantMessage(const LLUUID& from_id, bool from_group, const LLUUID& to_id, U8 offline, U8 dialog,
                                   const LLUUID& session_id, U32 timestamp, const std::string& from_name,
                                   const std::string& message, U32 parent_estate_id, const LLUUID& region_id,
                                   const LLVector3& position, const U8* binary_bucket, S32 binary_bucket_size,
                                   const LLHost& sender, const LLSD& extras);

        struct LiveMessageScope
        {
            LiveMessageScope();
            ~LiveMessageScope();
        };
        bool inLiveMessage();

        bool isSubscribed(const std::string& name);

        void forwardHandler(LLMessageSystem* msg, void** user_data);
        void unclaimedHandler(LLMessageSystem* msg, void** user_data);

        void    subscribe(const char* message_name);
        int32_t poll(char* buffer, int32_t capacity);
        void    send(const char* json);
        void    enqueueOp(const char* json);
    }
}
