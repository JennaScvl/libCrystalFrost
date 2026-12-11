/*
 * libcrystalfrost - the UI model channel (see cf_ui_model.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_ui_model.h"

#include <map>
#include <set>

namespace cf
{
    namespace uimodel
    {
        namespace
        {
            std::vector<Outgoing> sOutgoing;
            std::map<std::string, std::function<void(const LLSD&)>> sHandlers;
            std::vector<std::function<void()>> sFlushes;
            // The renderer's action sequence numbers ("seq"): per channel, the last one handled. Every message on the
            // channel carries it as "ack", so the renderer knows which of its own changes the message already answers
            // (it keeps showing the user's value until then). An action that published nothing gets a bare
            // {"kind":"ack"} at the end of the frame, so a refused change is answered too.
            std::map<std::string, LLSD::Integer> sLastSeq;
            std::set<std::string> sAckDue;
        }

        void publish(const std::string& channel, const LLSD& message)
        {
            Outgoing out;
            out.channel = channel;
            out.message = message;
            auto seq = sLastSeq.find(channel);
            if (seq != sLastSeq.end())
            {
                out.message["ack"] = seq->second;
                sAckDue.erase(channel);
            }
            sOutgoing.push_back(std::move(out));
        }

        void registerHandler(const std::string& channel, std::function<void(const LLSD&)> handler)
        {
            sHandlers[channel] = std::move(handler);
        }

        void registerFlush(std::function<void()> flush)
        {
            sFlushes.push_back(std::move(flush));
        }

        void action(const LLSD& in)
        {
            const std::string channel = in["channel"].asString();
            auto it = sHandlers.find(channel);
            if (it == sHandlers.end() || !it->second)
            {
                LL_WARNS("UIModel") << "No handler for UI model channel '" << channel << "' (action '"
                                    << in["action"].asString() << "')" << LL_ENDL;
                return;
            }
            if (in.has("seq"))
            {
                sLastSeq[channel] = in["seq"].asInteger();
                sAckDue.insert(channel);
            }
            it->second(in);
        }

        void takeOutgoing(std::vector<Outgoing>& out)
        {
            for (const auto& flush : sFlushes)
            {
                flush();
            }
            for (const std::string& channel : sAckDue)
            {
                Outgoing ack;
                ack.channel = channel;
                ack.message = LLSD::emptyMap();
                ack.message["kind"] = "ack";
                ack.message["ack"] = sLastSeq[channel];
                sOutgoing.push_back(std::move(ack));
            }
            sAckDue.clear();
            if (sOutgoing.empty())
            {
                return;
            }
            out.insert(out.end(), std::make_move_iterator(sOutgoing.begin()), std::make_move_iterator(sOutgoing.end()));
            sOutgoing.clear();
        }

        void reset()
        {
            sOutgoing.clear();
            sLastSeq.clear();
            sAckDue.clear();
        }
    }
}
