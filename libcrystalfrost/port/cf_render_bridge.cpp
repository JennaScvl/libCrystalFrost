/*
 * libcrystalfrost - render bridge (see cf_render_bridge.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_render_bridge.h"

namespace cf
{
    namespace render
    {
        namespace
        {
            Bridge  sNullBridge;
            Bridge* sBridge = &sNullBridge;
        }

        Bridge& bridge()
        {
            return *sBridge;
        }

        void setBridge(Bridge* bridge)
        {
            sBridge = bridge ? bridge : &sNullBridge;
        }

        namespace
        {
            S32 sMotionScopeDepth = 0;  // network thread only
        }

        MotionScope::MotionScope()
        {
            ++sMotionScopeDepth;
        }

        MotionScope::~MotionScope()
        {
            --sMotionScopeDepth;
        }

        bool inMotionScope()
        {
            return sMotionScopeDepth > 0;
        }
    }
}
