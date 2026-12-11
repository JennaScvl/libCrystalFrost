/*
 * libcrystalfrost - teleports and region crossings: the session's side of Firestorm's handlers.
 *
 * Firestorm's teleport and crossing code (seams/llagent.cpp's teleport section, port/cf_teleport_messages.cpp:
 * process_teleport_start / progress / failed / finish / local, process_agent_movement_complete,
 * process_crossed_region) runs verbatim. Where it creates a region or hands one its seed capability, the session
 * keeps its own record of the region too (client/cf_region.h: the circuit, capabilities, event queue, terrain), so
 * those calls go through the functions below, defined in client/cf_session.cpp:
 *
 *   addRegion()          LLWorld::getInstance()->addRegion(handle, host, size_x, size_y) (Firestorm's semantics: an
 *                        alive region on the same host is reused; else it is replaced)
 *   setSeedCapability()  LLViewerRegion::setSeedCapability(url) (a duplicate seed is ignored; else the region's
 *                        capabilities and event queue start again from the new seed)
 *   agentMovementCompleted()  process_agent_movement_complete(): gAgentMovementCompleted = true
 *   agentRegionChanged() process_agent_movement_complete(), after gObjectList.shiftObjects(shift): the agent's region
 *                        changed (a teleport or a crossing). The session makes it its agent region and tells the
 *                        renderer the origin moved (CF_EVENT_ORIGIN_SHIFT).
 *
 * The teleport SLapp and location SLURLs are port/llurldispatcher.cpp (LLTeleportHandler, LLURLDispatcherImpl).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_TELEPORT_H
#define CF_TELEPORT_H

#include <string>

#include "stdtypes.h"

class LLHost;
class LLVector3;
class LLViewerRegion;

namespace cf
{
    namespace teleport
    {
        // client/cf_session.cpp
        LLViewerRegion* addRegion(const U64& region_handle, const LLHost& host, U32 region_size_x, U32 region_size_y);
        void            setSeedCapability(LLViewerRegion* regionp, const std::string& url);
        void            agentMovementCompleted();
        void            agentRegionChanged(LLViewerRegion* regionp, const LLVector3& shift, bool is_teleport);
        // gViewerWindow->sendShapeToSim() (the session's AgentHeightWidth to the agent region)
        void            sendShapeToSim();

        // port/cf_teleport_messages.cpp
        // process_teleport_finish's "new LLPostTeleportNotifiers()" (the C# asks: op post_teleport_notifiers)
        void            startPostTeleportNotifiers();
    }
}

#endif // CF_TELEPORT_H
