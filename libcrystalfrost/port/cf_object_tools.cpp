/*
 * libcrystalfrost - generic object tools for renderer-built windows (see cf_object_tools.h). The messages and uploads
 * are Firestorm's (llselectmgr.cpp packObjectDescription, llpanelcontents.cpp createTaskInventoryItemHelper,
 * llpreviewscript.cpp LLLiveLSLEditor::saveIfNeeded); the channel is not Firestorm code.
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#include "llviewerprecompiledheaders.h"

#include "cf_object_tools.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "cf_ui_model.h"
#include "llagent.h"
#include "llfloaterperms.h"
#include "llfloatertools.h"
#include "llinventorytype.h"
#include "llpermissions.h"
#include "llselectmgr.h"
#include "llviewerassettype.h"
#include "llviewerassetupload.h"
#include "llviewerinventory.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llvoinventorylistener.h"
#include "message.h"

namespace cf::object_tools
{
    namespace
    {
        const char* CHANNEL = "object_tools";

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

        std::string hexKey(uint64_t key)
        {
            char text[17];
            std::snprintf(text, sizeof(text), "%016llx", (unsigned long long)key);
            return text;
        }

        LLViewerObject* findByKey(const std::string& hex)
        {
            const uint64_t key = std::strtoull(hex.c_str(), nullptr, 16);
            if (key == 0)
            {
                return nullptr;
            }
            for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
            {
                LLViewerObject* object = gObjectList.getObject(i);
                if (object && !object->isDead() && keyOf(object->getID()) == key && object->getRegion())
                {
                    return object;
                }
            }
            return nullptr;
        }

        LLSD sLastSelection;
        bool sAnySent = false;

        // ---- the selection ---------------------------------------------------------------------------------------------

        LLSD currentSelection()
        {
            LLSD s = LLSD::emptyMap();
            const bool open = gFloaterTools && gFloaterTools->getVisible();
            s["open"] = open;
            s["key"] = "";
            s["single"] = false;
            s["modify"] = false;
            if (!open)
            {
                return s;
            }
            LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getSelection();
            if (selection.isNull() || selection->getObjectCount() != 1)
            {
                return s;
            }
            LLSelectNode* node = selection->getFirstNode();
            LLViewerObject* object = node ? node->getObject() : nullptr;
            if (!object || object->isDead())
            {
                return s;
            }
            s["key"] = hexKey(keyOf(object->getID()));
            s["single"] = true;
            s["modify"] = object->permModify();
            if (node->mValid)
            {
                s["description"] = node->mDescription;
            }
            return s;
        }

        void flush()
        {
            LLSD now = currentSelection();
            if (sAnySent && llsd_equals(now, sLastSelection))
            {
                return;
            }
            sAnySent = true;
            sLastSelection = now;
            LLSD message = now;
            message["kind"] = "selection";
            cf::uimodel::publish(CHANNEL, message);
        }

        // ---- set_description ---------------------------------------------------------------------------------------------

        void setDescription(LLViewerObject* object, const std::string& text)
        {
            // LLSelectMgr::sendListToRegions("ObjectDescription", packAgentAndSessionID, packObjectDescription) for
            // one object
            LLMessageSystem* msg = gMessageSystem;
            msg->newMessageFast(_PREHASH_ObjectDescription);
            msg->nextBlockFast(_PREHASH_AgentData);
            msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
            msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
            msg->nextBlockFast(_PREHASH_ObjectData);
            msg->addU32Fast(_PREHASH_LocalID, object->getLocalID());
            msg->addStringFast(_PREHASH_Description, text);
            msg->sendReliable(object->getRegion()->getHost());
        }

        // ---- add_script ----------------------------------------------------------------------------------------------------

        void scriptAdded(const std::string& key, const std::string& name, bool ok, const std::string& message)
        {
            LLSD m = LLSD::emptyMap();
            m["kind"] = "script_added";
            m["key"] = key;
            m["name"] = name;
            m["ok"] = ok;
            m["message"] = message;
            cf::uimodel::publish(CHANNEL, m);
        }

        // Waits for the object's contents to show the new script by name, then saves its source.
        class PendingScript : public LLVOInventoryListener
        {
        public:
            std::string key;
            std::string name;
            std::string source;
            LLUUID objectId;
            F64 started = 0.0;
            bool done = false;

            void start(LLViewerObject* object)
            {
                objectId = object->getID();
                started = LLTimer::getElapsedSeconds();
                registerVOInventoryListener(object, nullptr);
            }

            void inventoryChanged(LLViewerObject* object, LLInventoryObject::object_list_t* inventory, S32, void*) override
            {
                if (done || !inventory)
                {
                    return;
                }
                for (const LLPointer<LLInventoryObject>& entry : *inventory)
                {
                    LLViewerInventoryItem* item = dynamic_cast<LLViewerInventoryItem*>(entry.get());
                    if (!item || item->getType() != LLAssetType::AT_LSL_TEXT || item->getName() != name)
                    {
                        continue;
                    }
                    done = true;
                    // LLLiveLSLEditor::saveIfNeeded: the source to the object's script, Mono, running
                    const std::string url = object->getRegion() ? object->getRegion()->getCapability("UpdateScriptTask") : "";
                    if (url.empty())
                    {
                        scriptAdded(key, name, false, "The region has no UpdateScriptTask capability");
                        break;
                    }
                    const std::string k = key, n = name;
                    LLResourceUploadInfo::ptr_t upload(std::make_shared<LLScriptAssetUpload>(objectId, item->getUUID(),
                        "mono", true, LLUUID::null, source,
                        [k, n](LLUUID, LLUUID, LLUUID, LLSD response)
                        {
                            const bool compiled = response["compiled"].asBoolean();
                            scriptAdded(k, n, compiled, compiled ? "" : "The script did not compile");
                        },
                        nullptr));
                    LLViewerAssetUpload::EnqueueInventoryUpload(url, upload);
                    break;
                }
                if (done)
                {
                    removeVOInventoryListener();
                }
            }
        };

        std::vector<std::unique_ptr<PendingScript>> sPending;

        void addScript(LLViewerObject* object, const std::string& key, const std::string& name, const std::string& source)
        {
            // LLPanelContents::createTaskInventoryItemHelper(object, AT_LSL_TEXT, IT_LSL, SST_LSL, name, {enabled, vm})
            LLPermissions perm;
            perm.init(gAgent.getID(), gAgent.getID(), LLUUID::null, LLUUID::null);
            perm.initMasks(
                PERM_ALL,
                PERM_ALL,
                LLFloaterPerms::getEveryonePerms("Scripts"),
                LLFloaterPerms::getGroupPerms("Scripts"),
                PERM_MOVE | LLFloaterPerms::getNextOwnerPerms("Scripts"));
            std::string desc;
            LLViewerAssetType::generateDescriptionFor(LLAssetType::AT_LSL_TEXT, desc);

            auto pending = std::make_unique<PendingScript>();
            pending->key = key;
            pending->name = name;
            pending->source = source;
            pending->start(object);
            sPending.push_back(std::move(pending));

            if (!object->getRegion()->getCapability("CreateTaskInventoryItem").empty())
            {
                LLSD params;
                params["enabled"] = true;
                params["vm"] = "mono";
                object->createInventoryItem(LLAssetType::AT_LSL_TEXT, LLInventoryType::IT_LSL, SST_LSL,
                    name, desc, perm, params,
                    [key, name](bool success, const LLSD& response)
                    {
                        if (!success)
                        {
                            scriptAdded(key, name, false, response["message"].asString());
                        }
                    });
            }
            else
            {
                // Fallback: use legacy RezScript UDP (llpanelcontents.cpp)
                LLPointer<LLViewerInventoryItem> new_item = new LLViewerInventoryItem(
                    LLUUID::null, LLUUID::null, perm, LLUUID::null, LLAssetType::AT_LSL_TEXT, LLInventoryType::IT_LSL,
                    name, desc, LLSaleInfo::DEFAULT, LLInventoryItemFlags::II_FLAGS_SUBTYPE_MASK & SST_LSL, time_corrected());
                object->saveScript(new_item, true, true, LLUUID::null);
                object->requestInventory();
            }
        }

        void expirePending()
        {
            const F64 now = LLTimer::getElapsedSeconds();
            for (auto it = sPending.begin(); it != sPending.end();)
            {
                PendingScript& p = **it;
                if (!p.done && now - p.started > 60.0)
                {
                    scriptAdded(p.key, p.name, false, "The new script never appeared in the object's contents");
                    p.done = true;
                }
                if (p.done)
                {
                    it = sPending.erase(it);   // ~LLVOInventoryListener removes the listener
                }
                else
                {
                    ++it;
                }
            }
        }

        void handle(const LLSD& in)
        {
            const std::string action = in["action"].asString();
            if (action == "set_description")
            {
                LLViewerObject* object = findByKey(in["key"].asString());
                if (object && object->permModify())
                {
                    setDescription(object, in["text"].asString());
                }
            }
            else if (action == "add_script")
            {
                const std::string key = in["key"].asString();
                const std::string name = in["name"].asString();
                LLViewerObject* object = findByKey(key);
                if (!object || !object->permModify() || name.empty())
                {
                    scriptAdded(key, name, false, "The object can't be modified");
                    return;
                }
                addScript(object, key, name, in["source"].asString());
            }
        }
    }

    void init()
    {
        cf::uimodel::registerHandler(CHANNEL, handle);
        cf::uimodel::registerFlush([]()
        {
            flush();
            expirePending();
        });
    }

    void reset()
    {
        // the objects are gone (or going): forget them without touching them
        for (auto& p : sPending)
        {
            p->clearVOInventoryListener();
        }
        sPending.clear();
        sLastSelection = LLSD();
        sAnySent = false;
    }
}
