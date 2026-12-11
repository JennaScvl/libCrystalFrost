/*
 * libcrystalfrost - the generic message API (API 65). See cf_msgapi.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_msgapi.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include <boost/json.hpp>

#include "llmath.h"
#include "llbase64.h"
#include "llhost.h"
#include "llmessagetemplate.h"
#include "llmessagetemplateparser.h"
#include "llquaternion.h"
#include "llsd.h"
#include "lluuid.h"
#include "v3dmath.h"
#include "v3math.h"
#include "v4math.h"
#include "message.h"
#include "net.h"            // u32_to_ip_string, ip_string_to_u32

#include "llagent.h"        // gAgent.sendReliableMessage() / sendMessage() ("host":"agent")
#include "llviewernetwork.h" // LLGridManager::isInOpenSim() (TeleportFinish region size)
#include "cf_json.h"

namespace cf
{
    // ---- PollQueue ------------------------------------------------------------------------------------------------

    void PollQueue::push(std::string&& json)
    {
        if (mList.sizeApprox() >= mCap)
        {
            // nobody is polling (no client running): never grow without bound
            LL_WARNS_ONCE("libcrystalfrost") << mName << ": the client is not polling; dropping" << LL_ENDL;
            return;
        }
        mList.push(std::move(json));
    }

    int32_t PollQueue::poll(char* buffer, int32_t capacity)
    {
        if (mPending.empty())
        {
            mList.drain([this](std::string& item) { mPending.push_back(std::move(item)); });
            if (mPending.empty())
            {
                return 0;
            }
        }
        const std::string& front = mPending.front();
        const int32_t size = (int32_t)llmin(front.size(), (size_t)0x7fffffff);
        if (!buffer || capacity < size)
        {
            return -size;
        }
        std::memcpy(buffer, front.data(), size);
        mPending.pop_front();
        return size;
    }

    namespace msgapi
    {
        namespace
        {
            enum class Kind { Subscribe, Send, Op };
            struct Command
            {
                Kind        kind;
                std::string text;
            };

            MpscList<Command>  gCommands;               // any thread -> library thread, in order
            PollQueue          gInbound("cf_msg_poll");  // library thread -> the client

            // library thread only
            std::map<std::string, LLMessageTemplate*> gTemplates;   // by name (our own parse of the template file)
            std::set<std::string>                     gSubscribed;
            std::function<void(const std::string&)>   gOpHandler;

            LLMessageTemplate* findTemplate(const std::string& name)
            {
                auto it = gTemplates.find(name);
                return it != gTemplates.end() ? it->second : nullptr;
            }

            std::string hostString(const LLHost& host)
            {
                return host.isOk() ? host.getIPandPort() : std::string();
            }

            boost::json::value bytesValue(const U8* data, size_t size)
            {
                boost::json::object o;
                o["b64"] = size ? LLBase64::encode(data, size) : std::string();
                return o;
            }

            // One variable of block blocknum, typed by the template.
            boost::json::value readVar(LLMessageSystem* msg, const char* block, const LLMessageVariable* var, S32 i,
                                       const LLSD& received)
            {
                const char* name = var->getName();
                switch (var->getType())
                {
                case MVT_U8:   { U8 v = 0;  msg->getU8Fast(block, name, v, i);  return v; }
                case MVT_U16:  { U16 v = 0; msg->getU16Fast(block, name, v, i); return v; }
                case MVT_U32:  { U32 v = 0; msg->getU32Fast(block, name, v, i); return v; }
                case MVT_S8:   { S8 v = 0;  msg->getS8Fast(block, name, v, i);  return v; }
                case MVT_S16:  { S16 v = 0; msg->getS16Fast(block, name, v, i); return v; }
                case MVT_S32:  { S32 v = 0; msg->getS32Fast(block, name, v, i); return v; }
                case MVT_U64:  { U64 v = 0; msg->getU64Fast(block, name, v, i); return boost::json::string(std::to_string(v)); }
                case MVT_S64:  { U64 v = 0; msg->getU64Fast(block, name, v, i); return boost::json::string(std::to_string((S64)v)); }
                case MVT_F32:  { F32 v = 0; msg->getF32Fast(block, name, v, i); return v; }
                case MVT_F64:  { F64 v = 0; msg->getF64Fast(block, name, v, i); return v; }
                case MVT_BOOL: { bool v = false; msg->getBOOLFast(block, name, v, i); return v; }
                case MVT_LLUUID: { LLUUID v; msg->getUUIDFast(block, name, v, i); return boost::json::string(v.asString()); }
                case MVT_LLVector3:
                {
                    LLVector3 v; msg->getVector3Fast(block, name, v, i);
                    return boost::json::array{ v.mV[0], v.mV[1], v.mV[2] };
                }
                case MVT_LLVector3d:
                {
                    LLVector3d v; msg->getVector3dFast(block, name, v, i);
                    return boost::json::array{ v.mdV[0], v.mdV[1], v.mdV[2] };
                }
                case MVT_LLVector4:
                {
                    LLVector4 v; msg->getVector4Fast(block, name, v, i);
                    return boost::json::array{ v.mV[0], v.mV[1], v.mV[2], v.mV[3] };
                }
                case MVT_LLQuaternion:
                {
                    // packed as Firestorm packs it (LLQuaternion::packToVector3): x, y, z with w >= 0
                    LLQuaternion q; msg->getQuatFast(block, name, q, i);
                    const LLVector3 packed = q.packToVector3();
                    return boost::json::array{ packed.mV[0], packed.mV[1], packed.mV[2] };
                }
                case MVT_IP_ADDR: { U32 v = 0; msg->getIPAddrFast(block, name, v, i); return boost::json::string(u32_to_ip_string(v)); }
                case MVT_IP_PORT: { U16 v = 0; msg->getIPPortFast(block, name, v, i); return v; }
                case MVT_FIXED:
                case MVT_VARIABLE:
                default:
                {
                    // the raw bytes. The template reader hands them over as they are; the event queue's LLSD reader
                    // holds a string field as an LLSD string, which getBinaryData can't read: take it as a string
                    // (plus the NUL the template's bytes carry).
                    const S32 size = msg->getSizeFast(block, i, name);
                    std::vector<U8> bytes(size > 0 ? (size_t)size : 0, 0);
                    if (size > 0)
                    {
                        msg->getBinaryDataFast(block, name, bytes.data(), size, i, size);
                    }
                    const bool all_zero = std::all_of(bytes.begin(), bytes.end(), [](U8 b) { return b == 0; });
                    if (size > 0 && all_zero)
                    {
                        std::string text;
                        msg->getStringFast(block, name, text, i);
                        if (!text.empty())
                        {
                            bytes.assign(text.begin(), text.end());
                            bytes.push_back(0);
                        }
                    }
                    return bytesValue(bytes.data(), bytes.size());
                }
                }
            }

            void pushMessage(const std::string& name, const std::string& sender, boost::json::object&& blocks,
                             const LLSD& extras)
            {
                boost::json::object root;
                root["name"] = name;
                root["sender"] = sender;
                root["blocks"] = std::move(blocks);
                if (extras.isMap())
                {
                    boost::system::error_code ec;
                    boost::json::value cf = boost::json::parse(cf::to_json(extras), ec);
                    if (!ec)
                    {
                        root["cf"] = std::move(cf);
                    }
                }
                gInbound.push(boost::json::serialize(root));
            }

            // ---- sending ----

            U64 jsonU64(const boost::json::value& v)
            {
                if (v.is_string())
                {
                    return std::strtoull(v.as_string().c_str(), nullptr, 10);
                }
                if (v.is_uint64()) return v.as_uint64();
                if (v.is_int64()) return (U64)v.as_int64();
                if (v.is_double()) return (U64)v.as_double();
                return 0;
            }

            F64 jsonF64(const boost::json::value& v)
            {
                if (v.is_double()) return v.as_double();
                if (v.is_int64()) return (F64)v.as_int64();
                if (v.is_uint64()) return (F64)v.as_uint64();
                if (v.is_bool()) return v.as_bool() ? 1.0 : 0.0;
                if (v.is_string()) return std::atof(v.as_string().c_str());
                return 0.0;
            }

            S64 jsonS64(const boost::json::value& v)
            {
                if (v.is_int64()) return v.as_int64();
                if (v.is_uint64()) return (S64)v.as_uint64();
                if (v.is_double()) return (S64)v.as_double();
                if (v.is_bool()) return v.as_bool() ? 1 : 0;
                if (v.is_string()) return std::strtoll(v.as_string().c_str(), nullptr, 10);
                return 0;
            }

            F64 jsonAt(const boost::json::value& v, size_t i)
            {
                return (v.is_array() && v.as_array().size() > i) ? jsonF64(v.as_array()[i]) : 0.0;
            }

            void addVar(LLMessageSystem* msg, const LLMessageVariable* var, const boost::json::value* value)
            {
                static const boost::json::value null_value;
                const boost::json::value& v = value ? *value : null_value;
                const char* name = var->getName();
                switch (var->getType())
                {
                case MVT_U8:   msg->addU8Fast(name, (U8)jsonS64(v)); break;
                case MVT_U16:  msg->addU16Fast(name, (U16)jsonS64(v)); break;
                case MVT_U32:  msg->addU32Fast(name, (U32)jsonU64(v)); break;
                case MVT_S8:   msg->addS8Fast(name, (S8)jsonS64(v)); break;
                case MVT_S16:  msg->addS16Fast(name, (S16)jsonS64(v)); break;
                case MVT_S32:  msg->addS32Fast(name, (S32)jsonS64(v)); break;
                case MVT_U64:  msg->addU64Fast(name, jsonU64(v)); break;
                case MVT_S64:  msg->addU64Fast(name, (U64)jsonS64(v)); break;
                case MVT_F32:  msg->addF32Fast(name, (F32)jsonF64(v)); break;
                case MVT_F64:  msg->addF64Fast(name, jsonF64(v)); break;
                case MVT_BOOL: msg->addBOOLFast(name, v.is_bool() ? v.as_bool() : jsonS64(v) != 0); break;
                case MVT_LLUUID:
                    msg->addUUIDFast(name, v.is_string() ? LLUUID(std::string(v.as_string().c_str())) : LLUUID::null);
                    break;
                case MVT_LLVector3:
                    msg->addVector3Fast(name, LLVector3((F32)jsonAt(v, 0), (F32)jsonAt(v, 1), (F32)jsonAt(v, 2)));
                    break;
                case MVT_LLVector3d:
                    msg->addVector3dFast(name, LLVector3d(jsonAt(v, 0), jsonAt(v, 1), jsonAt(v, 2)));
                    break;
                case MVT_LLVector4:
                    msg->addVector4Fast(name, LLVector4((F32)jsonAt(v, 0), (F32)jsonAt(v, 1), (F32)jsonAt(v, 2),
                                                        (F32)jsonAt(v, 3)));
                    break;
                case MVT_LLQuaternion:
                {
                    LLQuaternion q;
                    q.unpackFromVector3(LLVector3((F32)jsonAt(v, 0), (F32)jsonAt(v, 1), (F32)jsonAt(v, 2)));
                    msg->addQuatFast(name, q);
                    break;
                }
                case MVT_IP_ADDR:
                    msg->addIPAddrFast(name, v.is_string() ? ip_string_to_u32(v.as_string().c_str()) : (U32)jsonU64(v));
                    break;
                case MVT_IP_PORT: msg->addIPPortFast(name, (U16)jsonS64(v)); break;
                case MVT_FIXED:
                case MVT_VARIABLE:
                default:
                {
                    std::string bytes;
                    if (v.is_string())
                    {
                        // a plain string: UTF-8 + NUL, as addString does
                        msg->addStringFast(name, std::string(v.as_string().c_str()));
                        break;
                    }
                    if (v.is_object() && v.as_object().contains("b64") && v.as_object().at("b64").is_string())
                    {
                        bytes = LLBase64::decodeAsString(std::string(v.as_object().at("b64").as_string().c_str()));
                    }
                    if (var->getType() == MVT_FIXED)
                    {
                        bytes.resize(var->getSize(), '\0');     // a fixed field always has its template size
                    }
                    msg->addBinaryDataFast(name, bytes.data(), (S32)bytes.size());
                    break;
                }
                }
            }

            void sendNow(const std::string& text)
            {
                LLMessageSystem* msg = gMessageSystem;
                if (!msg)
                {
                    LL_WARNS("libcrystalfrost") << "cf_msg_send without a message system: " << text << LL_ENDL;
                    return;
                }
                boost::system::error_code ec;
                boost::json::value root = boost::json::parse(text, ec);
                if (ec || !root.is_object())
                {
                    LL_WARNS("libcrystalfrost") << "cf_msg_send: not a JSON object: " << text << LL_ENDL;
                    return;
                }
                const boost::json::object& o = root.as_object();
                const std::string name = (o.contains("name") && o.at("name").is_string())
                                       ? std::string(o.at("name").as_string().c_str()) : std::string();
                LLMessageTemplate* tmpl = findTemplate(name);
                if (!tmpl)
                {
                    LL_WARNS("libcrystalfrost") << "cf_msg_send: unknown message \"" << name << "\"" << LL_ENDL;
                    return;
                }
                const bool reliable = !o.contains("reliable") || !o.at("reliable").is_bool() || o.at("reliable").as_bool();
                const std::string host = (o.contains("host") && o.at("host").is_string())
                                       ? std::string(o.at("host").as_string().c_str()) : std::string("agent");
                const boost::json::object* blocks = (o.contains("blocks") && o.at("blocks").is_object())
                                                  ? &o.at("blocks").as_object() : nullptr;

                LLHost target;
                if (host != "agent")
                {
                    target = LLHost(host);
                    if (!target.isOk())
                    {
                        LL_WARNS("libcrystalfrost") << "cf_msg_send: bad host \"" << host << "\" for " << name << LL_ENDL;
                        return;
                    }
                }
                else if (!gAgent.getRegion())
                {
                    LL_WARNS("libcrystalfrost") << "cf_msg_send: " << name << " to the agent region without one" << LL_ENDL;
                    return;
                }

                // Built in the template's block and variable order.
                msg->newMessageFast(tmpl->mName);
                for (const LLMessageBlock* block : tmpl->mMemberBlocks)
                {
                    const boost::json::array* entries = nullptr;
                    if (blocks && blocks->contains(block->mName))
                    {
                        const boost::json::value& b = blocks->at(block->mName);
                        if (b.is_array())
                        {
                            entries = &b.as_array();
                        }
                    }
                    size_t count = entries ? entries->size() : 0;
                    if (block->mType == MBT_SINGLE)
                    {
                        count = 1;      // a single block is always there (missing vars are zero)
                    }
                    else if (block->mType == MBT_MULTIPLE)
                    {
                        count = (size_t)block->mNumber;
                    }
                    for (size_t i = 0; i < count; ++i)
                    {
                        const boost::json::object* entry = nullptr;
                        if (entries && i < entries->size() && (*entries)[i].is_object())
                        {
                            entry = &(*entries)[i].as_object();
                        }
                        msg->nextBlockFast(block->mName);
                        for (const LLMessageVariable* var : block->mMemberVariables)
                        {
                            const boost::json::value* value = nullptr;
                            if (entry && entry->contains(var->getName()))
                            {
                                value = &entry->at(var->getName());
                            }
                            addVar(msg, var, value);
                        }
                    }
                }

                if (host == "agent")
                {
                    if (reliable)
                        gAgent.sendReliableMessage();
                    else
                        gAgent.sendMessage();
                }
                else
                {
                    if (reliable)
                        msg->sendReliable(target);
                    else
                        msg->sendMessage(target);
                }
            }
        }

        // ---- library thread ---------------------------------------------------------------------------------------

        void init(const std::string& template_file)
        {
            if (!gTemplates.empty())
            {
                return;
            }
            std::ifstream in(template_file, std::ios::binary);
            if (!in)
            {
                LL_WARNS("libcrystalfrost") << "msgapi: can't read " << template_file << LL_ENDL;
                return;
            }
            std::stringstream body;
            body << in.rdbuf();
            const std::string text = body.str();
            LLTemplateTokenizer tokens(text);
            LLTemplateParser parsed(tokens);
            for (auto it = parsed.getMessagesBegin(); it != parsed.getMessagesEnd(); ++it)
            {
                // kept for the life of the process (the message system's own copies are private)
                gTemplates[(*it)->mName] = *it;
            }
            LL_INFOS("libcrystalfrost") << "msgapi: " << gTemplates.size() << " message templates" << LL_ENDL;
        }

        void setOpHandler(std::function<void(const std::string& json)> handler)
        {
            gOpHandler = std::move(handler);
        }

        void tick()
        {
            // Everything queued so far, in the order the client made it.
            gCommands.drain([](Command& command)
            {
                switch (command.kind)
                {
                case Kind::Subscribe:
                    if (!findTemplate(command.text))
                    {
                        LL_WARNS("libcrystalfrost") << "cf_msg_subscribe: unknown message \"" << command.text << "\""
                                                    << LL_ENDL;
                    }
                    else if (gSubscribed.insert(command.text).second)
                    {
                        LL_INFOS("libcrystalfrost") << "cf_msg_subscribe: " << command.text << " goes to the client"
                                                    << LL_ENDL;
                    }
                    break;
                case Kind::Send:
                    sendNow(command.text);
                    break;
                case Kind::Op:
                    if (gOpHandler)
                    {
                        gOpHandler(command.text);
                    }
                    break;
                }
            });

            // The subscriptions, re-applied every frame: the session (re)registers its handlers at login, after the
            // client may have subscribed.
            if (gMessageSystem)
            {
                for (const std::string& name : gSubscribed)
                {
                    if (LLMessageTemplate* tmpl = findTemplate(name))
                    {
                        gMessageSystem->setHandlerFuncFast(tmpl->mName, forwardHandler);
                    }
                }
            }
        }

        bool isSubscribed(const std::string& name)
        {
            return gSubscribed.count(name) != 0;
        }

        void forward(LLMessageSystem* msg, const LLSD& extras)
        {
            if (!msg)
            {
                return;
            }
            const char* name = msg->getMessageName();
            LLMessageTemplate* tmpl = name ? findTemplate(name) : nullptr;
            if (!tmpl)
            {
                LL_WARNS("libcrystalfrost") << "msgapi: no template for " << (name ? name : "(none)") << LL_ENDL;
                return;
            }
            const LLSD received;    // unused (the variable fields are read by size)
            boost::json::object blocks;
            for (const LLMessageBlock* block : tmpl->mMemberBlocks)
            {
                boost::json::array entries;
                const S32 count = msg->getNumberOfBlocksFast(block->mName);
                for (S32 i = 0; i < count; ++i)
                {
                    boost::json::object entry;
                    for (const LLMessageVariable* var : block->mMemberVariables)
                    {
                        entry[var->getName()] = readVar(msg, block->mName, var, i, received);
                    }
                    entries.push_back(std::move(entry));
                }
                blocks[block->mName] = std::move(entries);
            }
            pushMessage(name, hostString(msg->getSender()), std::move(blocks), extras);
        }

        void forwardBlocks(const std::string& name, const std::string& sender, boost::json::object&& blocks,
                           const LLSD& extras)
        {
            pushMessage(name, sender, std::move(blocks), extras);
        }

        namespace
        {
            int gLiveDepth = 0;     // library thread
            boost::json::value stringBytes(const std::string& text)
            {
                std::vector<U8> bytes(text.begin(), text.end());
                bytes.push_back(0);
                return bytesValue(bytes.data(), bytes.size());
            }
        }

        LiveMessageScope::LiveMessageScope()  { ++gLiveDepth; }
        LiveMessageScope::~LiveMessageScope() { --gLiveDepth; }
        bool inLiveMessage()                  { return gLiveDepth > 0; }

        void forwardInstantMessage(const LLUUID& from_id, bool from_group, const LLUUID& to_id, U8 offline, U8 dialog,
                                   const LLUUID& session_id, U32 timestamp, const std::string& from_name,
                                   const std::string& message, U32 parent_estate_id, const LLUUID& region_id,
                                   const LLVector3& position, const U8* binary_bucket, S32 binary_bucket_size,
                                   const LLHost& sender, const LLSD& extras)
        {
            boost::json::object agent;
            agent["AgentID"] = from_id.asString();
            agent["SessionID"] = LLUUID::null.asString();
            boost::json::object mb;
            mb["FromGroup"] = from_group;
            mb["ToAgentID"] = to_id.asString();
            mb["ParentEstateID"] = parent_estate_id;
            mb["RegionID"] = region_id.asString();
            mb["Position"] = boost::json::array{ position.mV[0], position.mV[1], position.mV[2] };
            mb["Offline"] = offline;
            mb["Dialog"] = dialog;
            mb["ID"] = session_id.asString();
            mb["Timestamp"] = timestamp;
            mb["FromAgentName"] = stringBytes(from_name);
            mb["Message"] = stringBytes(message);
            mb["BinaryBucket"] = bytesValue(binary_bucket, binary_bucket_size > 0 ? (size_t)binary_bucket_size : 0);
            boost::json::object blocks;
            blocks["AgentData"] = boost::json::array{ std::move(agent) };
            blocks["MessageBlock"] = boost::json::array{ std::move(mb) };
            // the template's other blocks, empty (every block is present)
            if (LLMessageTemplate* tmpl = findTemplate("ImprovedInstantMessage"))
            {
                for (const LLMessageBlock* block : tmpl->mMemberBlocks)
                {
                    if (!blocks.contains(block->mName))
                    {
                        blocks[block->mName] = boost::json::array();
                    }
                }
            }
            pushMessage("ImprovedInstantMessage", hostString(sender), std::move(blocks), extras);
        }

        void forwardHandler(LLMessageSystem* msg, void**)
        {
            LLSD extras;
#ifdef OPENSIM
            // <FS:CR> Aurora Sim: process_teleport_finish() reads the OpenSim region size, which is not in the
            // template (it comes in the event queue's LLSD), so the template-driven forward() drops it. Read it the
            // way Firestorm does and pass it in "cf" (llviewermessage.cpp process_teleport_finish).
            const char* name = msg ? msg->getMessageName() : nullptr;
            if (name && !strcmp(name, "TeleportFinish") && LLGridManager::getInstance()->isInOpenSim())
            {
                U32 region_size_x = 256;
                U32 region_size_y = 256;
                msg->getU32Fast(_PREHASH_Info, _PREHASH_RegionSizeX, region_size_x);
                msg->getU32Fast(_PREHASH_Info, _PREHASH_RegionSizeY, region_size_y);
                extras["region_size_x"] = (LLSD::Integer)region_size_x;
                extras["region_size_y"] = (LLSD::Integer)region_size_y;
            }
            // </FS:CR>
#endif
            forward(msg, extras);
        }

        void unclaimedHandler(LLMessageSystem* msg, void**)
        {
            const char* name = msg ? msg->getMessageName() : nullptr;
            LL_WARNS("libcrystalfrost") << (name ? name : "(message)")
                                        << " arrived, but the client has not claimed it (cf_msg_subscribe): the "
                                           "teleport service is not running" << LL_ENDL;
        }

        // ---- any thread -------------------------------------------------------------------------------------------

        void subscribe(const char* message_name)
        {
            if (message_name && *message_name)
            {
                gCommands.push(Command{ Kind::Subscribe, message_name });
            }
        }

        int32_t poll(char* buffer, int32_t capacity)
        {
            return gInbound.poll(buffer, capacity);
        }

        void send(const char* json)
        {
            if (json && *json)
            {
                gCommands.push(Command{ Kind::Send, json });
            }
        }

        void enqueueOp(const char* json)
        {
            if (json && *json)
            {
                gCommands.push(Command{ Kind::Op, json });
            }
        }
    }
}
