/*
 * libcrystalfrost - an object's description for the renderer (see cf_object_description.h). Not Firestorm code; the
 * request is LLSelectMgr::requestObjectPropertiesFamily().
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#include "llviewerprecompiledheaders.h"

#include "cf_object_description.h"

#include <cstring>
#include <unordered_set>

#include "llselectmgr.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"

namespace cf::object_description
{
    namespace
    {
        Callback sCallback = nullptr;
        std::unordered_set<LLUUID> sPending;

        // cf_object_keys.h's fold (client/ is not on this module's include path)
        uint64_t keyOf(const LLUUID& id)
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
    }

    void setCallback(Callback callback)
    {
        sCallback = callback;
    }

    bool request(uint64_t object_key)
    {
        if (object_key == 0)
        {
            return false;
        }
        for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
        {
            LLViewerObject* object = gObjectList.getObject(i);
            if (!object || object->isDead() || keyOf(object->getID()) != object_key || !object->getRegion())
            {
                continue;
            }
            sPending.insert(object->getID());
            LLSelectMgr::getInstance()->requestObjectPropertiesFamily(object);
            return true;
        }
        return false;
    }

    void onPropertiesFamily(const LLUUID& id, const std::string& description)
    {
        if (sPending.erase(id) == 0 || !sCallback)
        {
            return;
        }
        sCallback(keyOf(id), description);
    }

    void reset()
    {
        sPending.clear();
    }
}
