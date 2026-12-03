/*
 * libcrystalfrost - the UI model channel: one event type (CF_EVENT_UI_MODEL) that many renderer-built windows share.
 *
 * A window the renderer builds itself (the conversations window, the chat bar, the contacts, and later the
 * profile, pay, map, group windows...) talks to the library on a named channel. The library publishes
 * messages (LLSD maps that always have "kind") on a channel; the client drains them once per frame into
 * CF_EVENT_UI_MODEL (text = the channel, json = the message). The renderer answers with cf_ui_input
 * {"op":"model", "channel": name, "action": ..., ...}, which is handed to the channel's handler.
 *
 * Each channel documents its own messages and actions (port/cf_chat_model.h: "chat", "contacts" and the
 * open-window requests).
 *
 * ACKNOWLEDGEMENT: an action may carry "seq" (the renderer's own increasing number). Every message published on its
 * channel after the library handled it carries "ack": the last seq handled on that channel. When handling an action
 * published nothing on its channel that frame, the library sends {"kind":"ack", "ack"} at the end of the frame. The
 * renderer shows the user's change at once and ignores the library's older value for it until a message's ack covers
 * the action: then the library's value stands (the same value, or a refusal).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_UI_MODEL_H
#define CF_UI_MODEL_H

#include <functional>
#include <string>
#include <vector>

#include "llsd.h"

namespace cf
{
    namespace uimodel
    {
        void publish(const std::string& channel, const LLSD& message);

        void registerHandler(const std::string& channel, std::function<void(const LLSD&)> handler);

        void action(const LLSD& in);

        void registerFlush(std::function<void()> flush);

        struct Outgoing
        {
            std::string channel;
            LLSD        message;
        };

        void takeOutgoing(std::vector<Outgoing>& out);

        void reset();
    }
}

#endif
