/*
 * libcrystalfrost - fs object keys: the stable 64-bit id the renderer camera's events use for an object
 * (cf_camera_state.focus_object, cf_camera_object.key, cf_follow_cam_params.object; see "Renderer camera" in
 * include/libcrystalfrost.h).
 *
 * The key is the object's UUID folded to 64 bits (its two halves xored; 1 if that is 0), so it is the same for
 * an object the library only knows by id (a scripted follow camera's source) and does not change when the
 * object moves between regions or is re-created from the cache. 0 means "no object".
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <cstdint>
#include <cstring>

#include "lluuid.h"

class LLViewerObject;

namespace cf
{
    inline uint64_t objectKey(const LLUUID& id)
    {
        if (id.isNull())
        {
            return 0;
        }
        uint64_t low = 0;
        uint64_t high = 0;
        std::memcpy(&low, id.mData, sizeof(low));
        std::memcpy(&high, id.mData + sizeof(low), sizeof(high));
        const uint64_t key = low ^ high;
        return key != 0 ? key : 1;
    }

    // Defined where LLViewerObject is complete: objectKey(object->getID()), 0 for none.
    uint64_t objectKey(const LLViewerObject* object);
}
