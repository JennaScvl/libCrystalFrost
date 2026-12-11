/*
 * libcrystalfrost - the outfit bridge (API 72): Firestorm's outfit / wearing logic (LLAppearanceMgr, LLAgentWearables'
 * decisions, LLAgentWearablesFetch / LLInitialWearablesFetch, LLOutfitObserver's dirty state, the attachments' COF
 * links, RLVa force-wear's appearance part) runs in C# (unity/Runtime/Outfits) on the Unity main thread. This is the
 * native half, carried on the API 71 wearable bridge's queues (cf_wearable_poll / cf_wearable_op; the events and ops
 * are listed in client/cf_wearable_bridge.h, "API 72").
 *
 *   - Seams. The native callers of LLAppearanceMgr's mutators (the inventory menus and drops, RLVa, the login
 *     sequence, LLVOAvatarSelf's attach / detach, LLAgentWearables' callbacks) still call LLAppearanceMgr; its
 *     mutators only enqueue a "request" event (request()). A native LLInventoryCallback / nullary_func_t handed to a
 *     seam is held here (holdCallback / holdFunc) and run when the C# says so (ops callback_fire / callback_release /
 *     post_update), so Firestorm's call order across the seam is kept.
 *   - The passive wearable store. The library keeps Firestorm's LLAgentWearables / LLViewerWearable objects (its
 *     avatar, texture layers, cf_bake_raster, AgentSetAppearance and RLVa read them); the C# decides what is worn and
 *     sends set_worn where Firestorm calls LLAppearanceMgr::updateAgentWearables(); the library loads the assets through
 *     its LLWearableList and runs updateAgentWearables' RLVa notifications and LLAgentWearables::setWearableOutfit().
 *   - Snapshots. The self avatar's attachments (and the state the C# reads from gAgentAvatarp / LLGestureMgr /
 *     LLAttachmentsMgr) and the RLVa wear / detach lock state are published as events whenever they change.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <functional>
#include <string>

#include <boost/json.hpp>

#include "llpointer.h"
#include "llsd.h"
#include "lluuid.h"

class LLInventoryCallback;

namespace cf
{
namespace outfit_bridge
{
    // ---- library thread ----

    // A seam: {"ev":"request","what":what, ...fields} for the C#. fields is an LLSD map (UUIDs as strings).
    void request(const std::string& what, const LLSD& fields = LLSD::emptyMap());

    // Holds a native callback for the C#; the id goes into the request ("cb" / "post"), 0 for none.
    S32 holdCallback(const LLPointer<LLInventoryCallback>& cb);
    S32 holdFunc(const std::function<void()>& func);

    // Runs an API 72 op (called by the wearable bridge's runOp); false when the name is not one of them.
    bool runOp(const std::string& name, const boost::json::object& o);

    // Once a library frame (wearable_bridge::tick): set_worn's asset loads, the snapshots.
    void tick();

    // The model went away (logout): drop the held callbacks and the pending set_worn.
    void cleanup();

    // Test harnesses (cftest outfit_test): the LLSD -> JSON conversion and the request / hold plumbing without a
    // session; returns an empty string when everything checked out, else the failure.
    std::string selfTest();
}
}
