/**
 * libcrystalfrost seam standing in for newview/llgesturemgr.h.
 *
 * Firestorm's LLGestureMgr keeps the agent's active gestures (loaded from
 * gesture assets in inventory, activated through ActivateGestures /
 * DeactivateGestures) and plays them from chat triggers and hotkeys.
 * CF-PORT-NEXT(gestures): none of that is ported. The inventory code only
 * asks whether a gesture is active and (de)activates gestures it creates,
 * moves to the trash or wears; here no gesture is ever active and the
 * (de)activation requests are dropped (logged).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLGESTUREMGR_H
#define LL_LLGESTUREMGR_H

#include "llsingleton.h"
#include <functional>
#include <map>

class LLMultiGesture;
#include "lluuid.h"
#include "llviewerinventory.h"     // LLViewerInventoryItem::item_array_t (activateGestures)

class LLGestureMgr : public LLSingleton<LLGestureMgr>
{
    LLSINGLETON_EMPTY_CTOR(LLGestureMgr);

public:
    // Loads a gesture out of inventory into the in-memory active form
    // Note that the inventory item must exist, so we can look up the
    // asset id.
    // CF-PORT-NEXT(gestures): sends nothing, loads nothing.
    void activateGesture(const LLUUID& item_id)
    {
        LL_DEBUGS("Gesture") << "libcrystalfrost: gestures are not ported, not activating " << item_id << LL_ENDL;
    }

    // Activate a list of gestures
    // CF-PORT-NEXT(gestures): Firestorm loads the gesture assets and sends ActivateGestures; here nothing is
    //             activated (LLAppearanceMgr's outfit gestures, step C).
    void activateGestures(LLViewerInventoryItem::item_array_t& items)
    {
        LL_DEBUGS("Gesture") << "libcrystalfrost: gestures are not ported, not activating " << items.size() << " gestures" << LL_ENDL;
    }

    // Takes gesture out of active list and deletes it.
    // CF-PORT-NEXT(gestures): nothing is active, so nothing to take out.
    void deactivateGesture(const LLUUID& item_id) {}

    // CF-PORT-NEXT(gestures): Firestorm looks the base item up in mActive; nothing is ever active here.
    bool isGestureActive(const LLUUID& item_id) { return false; }

    // llgesturemgr.h, the calls the inventory's gesture items make. CF-PORT-NEXT(gestures): nothing loads, so the
    // loaded callback never runs and no gesture plays.
    typedef std::function<void (const LLUUID& id)> gesture_loaded_callback_t;
    void setGestureLoadedCallback(LLUUID inv_item_id, gesture_loaded_callback_t cb) { }
    void activateGestureWithAsset(const LLUUID& item_id, const LLUUID& asset_id, bool inform_server, bool deactivate_similar) { }
    bool isGesturePlaying(const LLUUID& item_id) { return false; }
    void playGesture(const LLUUID& item_id) { }
    void stopGesture(const LLUUID& item_id) { }

    // llgesturemgr.h, verbatim declarations; CF-PORT-NEXT(gestures): nothing is active, so no chat text triggers a
    // gesture (Firestorm returns false then, and the chat is sent as typed) and no trigger completes.
    typedef std::map<LLUUID, LLMultiGesture*> item_map_t;
    const item_map_t& getActiveGestures() const { return mActive; }
    bool triggerAndReviseString(const std::string &str, std::string *revised_string = NULL) { return false; }
    bool matchPrefix(const std::string& in_str, std::string* out_str) { return false; }
private:
    item_map_t mActive;
public:
};

#endif // LL_LLGESTUREMGR_H
