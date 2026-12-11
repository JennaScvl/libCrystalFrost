/*
 * libcrystalfrost - an object's description for the renderer (CF_EVENT_OBJECT_DESCRIPTION): the renderer names an
 * object by its object key ({"op":"object_description","key":"<16 hex digits>"}), the library asks the object's
 * region for its properties family (LLSelectMgr::requestObjectPropertiesFamily, flags 0, as Firestorm's hover tips
 * do) and hands the description back when the answer comes. Generic: the library does not read the text.
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#pragma once

#include <cstdint>
#include <string>

class LLUUID;

namespace cf::object_description
{
    // Where answers go (the client pushes the event); called on the network thread.
    using Callback = void (*)(uint64_t object_key, const std::string& description);
    void setCallback(Callback callback);

    // The renderer's request: false when no live object has that key.
    bool request(uint64_t object_key);

    // process_object_properties_family(): an answer (only requested objects are passed on).
    void onPropertiesFamily(const LLUUID& id, const std::string& description);

    // Logout.
    void reset();
}
