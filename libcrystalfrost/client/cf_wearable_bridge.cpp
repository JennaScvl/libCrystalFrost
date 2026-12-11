/*
 * libcrystalfrost - the wearable bridge (API 71; the API 72 outfit events and ops are client/cf_outfit_bridge.cpp). See cf_wearable_bridge.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_wearable_bridge.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <boost/json.hpp>

#include "cf_appearance.h"
#include "cf_event_queue.h"
#include "cf_outfit_bridge.h"
#include "cf_mpsc.h"
#include "cf_msgapi.h"      // PollQueue
#include "cf_textures.h"    // emitTexture, analyzeAlpha
#include "libcrystalfrost.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llagentwearables.h"
#include "llappearancemgr.h"
#include "llassetstorage.h"
#include "llavatarappearancedefines.h"
#include "llbase64.h"
#include "llfilesystem.h"
#include "lljoint.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewervisualparam.h"
#include "llviewerwearable.h"
#include "llvoavatarself.h"
#include "llwearable.h"
#include "llwearabletype.h"

namespace cf
{
namespace wearable_bridge
{
namespace
{
    namespace json = boost::json;
    using namespace LLAvatarAppearanceDefines;

    // ---- events (library thread -> the client) and ops (any thread -> library thread) ----
    PollQueue             gEvents("cf_wearable_poll", 4096);
    MpscList<std::string> gOps;

    // ---- library thread ----
    bool        gHolding = false;
    bool        gSelfDirty = false;
    std::string gLastWorn;
    F64         gLastWornCheck = 0.0;
    LLUUID      gLocal[BAKED_NUM_INDICES];      // the renderer's local composite per bake

    // ---- local composites: one worker at a time sends one (the mip chain is pixel work) ----
    struct Composite
    {
        S32             baked = 0;
        std::vector<U8> rgba;
        S32             width = 0;
        S32             height = 0;
        LLUUID          key;
    };
    struct Worker
    {
        std::thread               thread;
        std::atomic<bool>         done{ true };
        std::unique_ptr<Composite> job;
        ~Worker()
        {
            if (thread.joinable())
            {
                thread.join();
            }
        }
    };
    Worker                                gWorker;
    std::map<S32, std::unique_ptr<Composite>> gPending;   // latest per bake, waiting for the worker

    // ---- helpers ----
    const json::value* field(const json::object& o, const char* name)
    {
        auto it = o.find(name);
        return it == o.end() ? nullptr : &it->value();
    }

    std::string getStr(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        return v && v->is_string() ? std::string(v->as_string().c_str()) : std::string();
    }

    S64 getInt(const json::object& o, const char* name, S64 def)
    {
        const json::value* v = field(o, name);
        if (!v) return def;
        if (v->is_int64()) return v->as_int64();
        if (v->is_uint64()) return static_cast<S64>(v->as_uint64());
        if (v->is_double()) return static_cast<S64>(v->as_double());
        return def;
    }

    F64 getNum(const json::value& v)
    {
        if (v.is_double()) return v.as_double();
        if (v.is_int64()) return static_cast<F64>(v.as_int64());
        if (v.is_uint64()) return static_cast<F64>(v.as_uint64());
        return 0.0;
    }

    bool getBool(const json::object& o, const char* name, bool def)
    {
        const json::value* v = field(o, name);
        return v && v->is_bool() ? v->as_bool() : def;
    }

    LLUUID getUUID(const json::object& o, const char* name)
    {
        LLUUID id;
        id.set(getStr(o, name), false);
        return id;
    }

    void push(json::object&& o)
    {
        gEvents.push(json::serialize(o));
    }

    json::array vec3(const LLVector3& v)
    {
        return json::array{ v.mV[VX], v.mV[VY], v.mV[VZ] };
    }

    // The joint a full-table joint number names on the agent's avatar (cf_animation_emit.cpp holdParams' lookup).
    LLJoint* jointOf(LLVOAvatar* avatar, S32 number)
    {
        const S32 bones = static_cast<S32>(avatar->getSkeletonJointCount());
        if (number < bones)
        {
            return avatar->getSkeletonJoint(number);
        }
        if (avatar->mCollisionVolumes && number - bones < avatar->mNumCollisionVolumes)
        {
            return &avatar->mCollisionVolumes[number - bones];
        }
        return nullptr;
    }

    // ---- ops ----
    void paramTable()
    {
        json::object o;
        o["ev"] = "param_table";
        const Appearance* appearance = Appearance::current();
        const Appearance::VisualParamTable* table = appearance ? appearance->fullVisualParamTable() : nullptr;
        if (!table || !isAgentAvatarValid())
        {
            o["ok"] = false;
            o["error"] = !table ? "no avatar definitions" : "no agent avatar";
            push(std::move(o));
            return;
        }
        o["ok"] = true;
        o["table"] = json::object{ { "b64", LLBase64::encode(table->payload.data(), table->payload.size()) } };
        o["definition_version"] = LLWearable::getCurrentDefinitionVersion();

        json::array params;
        for (S32 id : table->ids)
        {
            json::object p;
            p["id"] = id;
            const LLViewerVisualParam* param = dynamic_cast<const LLViewerVisualParam*>(gAgentAvatarp->getVisualParam(id));
            p["wearable"] = param ? param->getWearableType() : -1;
            p["edit_group"] = param ? param->getEditGroup() : std::string();
            p["label"] = param ? param->getDisplayName() : std::string();
            p["label_min"] = param ? param->getMinDisplayName() : std::string();
            p["label_max"] = param ? param->getMaxDisplayName() : std::string();
            p["tweakable"] = param ? param->isTweakable() : false;
            // API 73: what LLPanelEditWearable::buildParamList sorts by and LLVisualParamHint renders with
            p["display_order"] = param ? param->getDisplayOrder() : 0.f;
            p["camera_distance"] = param ? param->getCameraDistance() : 0.f;
            p["camera_angle"] = param ? param->getCameraAngle() : 0.f;
            p["camera_elevation"] = param ? param->getCameraElevation() : 0.f;
            params.push_back(std::move(p));
        }
        o["params"] = std::move(params);

        const LLAvatarAppearanceDictionary* dict = LLAvatarAppearance::getDictionary();
        json::array textures;
        for (const auto& entry : dict->getTextures())
        {
            const LLAvatarAppearanceDictionary::TextureEntry* t = entry.second;
            json::object te;
            te["index"] = static_cast<S32>(entry.first);
            te["name"] = t->mName;
            te["wearable"] = static_cast<S32>(t->mWearableType);
            te["local"] = t->mIsLocalTexture;
            te["baked"] = t->mIsBakedTexture;
            te["baked_index"] = static_cast<S32>(t->mBakedTextureIndex);
            // LLViewerWearable::getDefaultTextureImageID
            LLUUID default_id = IMG_DEFAULT_AVATAR;
            if (!t->mDefaultImageName.empty())
            {
                default_id = LLUUID(gSavedSettings.getString(t->mDefaultImageName));
            }
            te["default_id"] = default_id.asString();
            textures.push_back(std::move(te));
        }
        o["textures"] = std::move(textures);

        json::array bakes;
        for (const auto& entry : dict->getBakedTextures())
        {
            const LLAvatarAppearanceDictionary::BakedEntry* b = entry.second;
            json::object be;
            be["index"] = static_cast<S32>(entry.first);
            be["texture"] = static_cast<S32>(b->mTextureIndex);
            json::array locals;
            for (ETextureIndex te : b->mLocalTextures)
            {
                locals.push_back(static_cast<S32>(te));
            }
            be["local_textures"] = std::move(locals);
            json::array wearables;
            for (LLWearableType::EType w : b->mWearables)
            {
                wearables.push_back(static_cast<S32>(w));
            }
            be["wearables"] = std::move(wearables);
            bakes.push_back(std::move(be));
        }
        o["bakes"] = std::move(bakes);
        push(std::move(o));
    }

    void selfParams()
    {
        json::object o;
        o["ev"] = "self_params";
        const Appearance* appearance = Appearance::current();
        const Appearance::VisualParamTable* table = appearance ? appearance->fullVisualParamTable() : nullptr;
        if (!table || !isAgentAvatarValid())
        {
            o["ok"] = false;
            push(std::move(o));
            return;
        }
        LLVOAvatarSelf* avatar = gAgentAvatarp;
        o["ok"] = true;
        o["sex"] = static_cast<S32>(avatar->getSex());
        json::array weights;
        for (S32 id : table->ids)
        {
            const LLVisualParam* param = avatar->getVisualParam(id);
            weights.push_back(param ? param->getWeight() : 0.f);
        }
        o["weights"] = std::move(weights);
        json::array joints;
        for (size_t j = 0; j < table->ownedJoints.size(); ++j)
        {
            LLJoint* joint = jointOf(avatar, table->ownedJoints[j]);
            if (!joint || joint->getName() != table->ownedJointNames[j])
            {
                continue;
            }
            U32 flags = 0;
            LLVector3 override_value;
            LLUUID mesh_id;
            if (joint->hasAttachmentPosOverride(override_value, mesh_id))
            {
                flags |= CF_CHARACTER_JOINT_POSITION_OVERRIDE;
            }
            if (joint->hasAttachmentScaleOverride(override_value, mesh_id))
            {
                flags |= CF_CHARACTER_JOINT_SCALE_OVERRIDE;
            }
            const LLVector3 position = joint->getPosition();
            const LLVector3 scale = joint->getScale();
            joints.push_back(json::array{ table->ownedJoints[j], table->ownedJointSkeletonIndex[j],
                                          position.mV[VX], position.mV[VY], position.mV[VZ],
                                          scale.mV[VX], scale.mV[VY], scale.mV[VZ], flags });
        }
        o["joints"] = std::move(joints);
        push(std::move(o));
    }

    std::string wornJson()
    {
        json::array list;
        for (S32 type = 0; type < LLWearableType::WT_COUNT; ++type)
        {
            const U32 count = gAgentWearables.getWearableCount((LLWearableType::EType)type);
            for (U32 index = 0; index < count; ++index)
            {
                const LLViewerWearable* wearable = gAgentWearables.getViewerWearable((LLWearableType::EType)type, index);
                if (!wearable)
                {
                    continue;
                }
                list.push_back(json::object{ { "type", type }, { "index", index },
                                             { "item_id", wearable->getItemID().asString() },
                                             { "asset_id", wearable->getAssetID().asString() },
                                             { "name", wearable->getName() } });
            }
        }
        json::object o;
        o["ev"] = "worn";
        o["wearables"] = std::move(list);
        return json::serialize(o);
    }

    struct FetchData
    {
        std::string request_id;
    };

    // LLWearableList::processGetAssetReply's read of the asset, the wearable parse left to the C#.
    void onAssetFetched(const LLUUID& uuid, LLAssetType::EType type, void* user_data, S32 status, LLExtStat ext_status)
    {
        std::unique_ptr<FetchData> data(static_cast<FetchData*>(user_data));
        json::object o;
        o["ev"] = "asset";
        o["request_id"] = data->request_id;
        o["asset_id"] = uuid.asString();
        o["asset_type"] = static_cast<S32>(type);
        o["status"] = status;
        std::string bytes;
        if (status >= 0)
        {
            LLFileSystem file(uuid, type, LLFileSystem::READ);
            const S32 size = file.getSize();
            if (size > 0)
            {
                bytes.resize(size);
                file.read(reinterpret_cast<U8*>(bytes.data()), size);
            }
        }
        o["ok"] = status >= 0 && !bytes.empty();
        o["data"] = json::object{ { "b64", bytes.empty() ? std::string() : LLBase64::encode(reinterpret_cast<const U8*>(bytes.data()), bytes.size()) } };
        push(std::move(o));
    }

    struct StoreData
    {
        std::string request_id;
        LLTransactionID tid;
    };

    // LLViewerWearable::onSaveNewAssetComplete (the notification is the C#'s).
    void onAssetStored(const LLUUID& asset_id, void* user_data, S32 status, LLExtStat ext_status)
    {
        std::unique_ptr<StoreData> data(static_cast<StoreData*>(user_data));
        json::object o;
        o["ev"] = "stored";
        o["request_id"] = data->request_id;
        o["ok"] = status == 0;
        o["status"] = status;
        o["asset_id"] = asset_id.asString();
        o["transaction_id"] = data->tid.asString();
        push(std::move(o));
    }

    LLViewerWearable* wearableOf(const json::object& o)
    {
        const S64 type = getInt(o, "type", -1);
        const S64 index = getInt(o, "index", 0);
        if (type < 0 || type >= LLWearableType::WT_COUNT || index < 0)
        {
            return nullptr;
        }
        return gAgentWearables.getViewerWearable((LLWearableType::EType)type, static_cast<U32>(index));
    }

    void setHolding(bool holding)
    {
        if (gHolding != holding)
        {
            gHolding = holding;
            gSelfDirty = true;
        }
        if (!holding)
        {
            for (LLUUID& id : gLocal)
            {
                id.setNull();       // the appearance names the server bakes again (and releases these)
            }
            gPending.clear();
            gSelfDirty = true;
        }
    }

    void runOp(const std::string& text)
    {
        boost::system::error_code ec;
        json::value root = json::parse(text, ec);
        if (ec || !root.is_object())
        {
            LL_WARNS("Wearable") << "wearable op is not a JSON object: " << text << LL_ENDL;
            return;
        }
        const json::object& o = root.as_object();
        const std::string name = getStr(o, "op");
        if (name == "param_table")
        {
            paramTable();
        }
        else if (name == "self_params")
        {
            selfParams();
        }
        else if (name == "worn")
        {
            gLastWorn = wornJson();
            gEvents.push(std::string(gLastWorn));
        }
        else if (name == "fetch")
        {
            // LLWearableList::getAsset
            const LLUUID asset_id = getUUID(o, "asset_id");
            const LLAssetType::EType type = (LLAssetType::EType)getInt(o, "asset_type", LLAssetType::AT_CLOTHING);
            auto* data = new FetchData{ getStr(o, "request_id") };
            if (!gAssetStorage || asset_id.isNull())
            {
                onAssetFetched(asset_id, type, data, LL_ERR_ASSET_REQUEST_FAILED, LLExtStat::NONE);
                return;
            }
            gAssetStorage->getAssetData(asset_id, type, &onAssetFetched, data);
        }
        else if (name == "store")
        {
            // LLViewerWearable::saveNewAsset: a new transaction's asset, stored through gAssetStorage
            const LLAssetType::EType type = (LLAssetType::EType)getInt(o, "asset_type", LLAssetType::AT_CLOTHING);
            std::string bytes;
            if (const json::value* d = field(o, "data"); d && d->is_object())
            {
                bytes = LLBase64::decodeAsString(getStr(d->as_object(), "b64"));
            }
            else
            {
                bytes = getStr(o, "text");
            }
            auto* data = new StoreData{ getStr(o, "request_id"), LLTransactionID() };
            if (!gAssetStorage || bytes.empty())
            {
                onAssetStored(LLUUID::null, data, LL_ERR_ASSET_REQUEST_FAILED, LLExtStat::NONE);
                return;
            }
            data->tid.generate();
            const LLAssetID asset_id = data->tid.makeAssetID(gAgent.getSecureSessionID());
            {
                LLFileSystem file(asset_id, type, LLFileSystem::APPEND);
                file.write(reinterpret_cast<const U8*>(bytes.data()), static_cast<S32>(bytes.size()));
            }
            const LLTransactionID tid = data->tid;
            gAssetStorage->storeAssetData(tid, type, &onAssetStored, data, false);
        }
        else if (name == "edit_begin")
        {
            LLVOAvatarSelf::onCustomizeStart(getBool(o, "disable_camera_switch", false));
            setHolding(true);
        }
        else if (name == "morph_camera")
        {
            // API 73: LLPanelEditWearable::changeCamera's camera half (the C# editor picked the subpart):
            // gMorphView->setCameraTargetJoint / setCameraTargetOffset / setCameraOffset, then, with
            // AppearanceCameraMovement, gAgentCamera.setFocusOnAvatar(false, getCameraAnimating()) and
            // LLMorphView::updateCamera (mCameraPitch = mCameraYaw = 0: the morph view's keys are not ported).
            if (!isAgentAvatarValid() || !gSavedSettings.getBOOL("AppearanceCameraMovement"))
            {
                return;
            }
            auto vec = [&](const char* key, const LLVector3& fallback) -> LLVector3
            {
                const json::value* v = field(o, key);
                if (!v || !v->is_array() || v->as_array().size() < 3)
                {
                    return fallback;
                }
                const json::array& a = v->as_array();
                return LLVector3((F32)a[0].to_number<double>(), (F32)a[1].to_number<double>(), (F32)a[2].to_number<double>());
            };
            LLJoint* target_joint = gAgentAvatarp->getJoint(getStr(o, "joint"));
            if (!target_joint)
            {
                target_joint = gAgentAvatarp->getJoint("mHead");
            }
            LLJoint* root_joint = gAgentAvatarp->getRootJoint();
            if (!target_joint || !root_joint)
            {
                return;
            }
            const LLVector3 target_offset = vec("target_offset", LLVector3(0.f, 0.f, 0.05f));
            const LLVector3 camera_offset = vec("camera_offset", LLVector3(-0.5f, 0.05f, 0.07f));
            gAgentCamera.setFocusOnAvatar(false, gAgentCamera.getCameraAnimating());
            const LLQuaternion& avatar_rot = root_joint->getWorldRotation();
            LLVector3d joint_pos = gAgent.getPosGlobalFromAgent(target_joint->getWorldPosition());
            LLVector3d target_pos = joint_pos + LLVector3d(target_offset * avatar_rot);
            LLVector3d camera_pos = joint_pos + LLVector3d(camera_offset * avatar_rot);
            gAgentCamera.setCameraPosAndFocusGlobal(camera_pos, target_pos, gAgent.getID());
        }
        else if (name == "edit_end")
        {
            LLVOAvatarSelf::onCustomizeEnd(getBool(o, "disable_camera_switch", false));
            setHolding(false);
        }
        else if (name == "set_params")
        {
            // LLScrollingPanelParamBase::onSliderMoved
            LLViewerWearable* wearable = wearableOf(o);
            const json::value* list = field(o, "params");
            if (!wearable || !list || !list->is_array() || !isAgentAvatarValid())
            {
                return;
            }
            for (const json::value& entry : list->as_array())
            {
                if (entry.is_array() && entry.as_array().size() >= 2)
                {
                    const S32 id = static_cast<S32>(getNum(entry.as_array()[0]));
                    const F32 weight = static_cast<F32>(getNum(entry.as_array()[1]));
                    if (wearable->getVisualParam(id))
                    {
                        wearable->setVisualParamWeight(id, weight, false);
                    }
                }
            }
            wearable->writeToAvatar(gAgentAvatarp);
            gAgentAvatarp->updateVisualParams();
        }
        else if (name == "set_texture")
        {
            // LLPanelEditWearable::onTexturePickerCommit
            LLViewerWearable* wearable = wearableOf(o);
            const S64 te = getInt(o, "te", -1);
            if (!wearable || te < 0 || te >= TEX_NUM_INDICES || !isAgentAvatarValid())
            {
                return;
            }
            LLViewerFetchedTexture* image = LLViewerTextureManager::getFetchedTexture(getUUID(o, "id"));
            if (image->getID() == IMG_DEFAULT)
            {
                image = LLViewerTextureManager::getFetchedTexture(IMG_DEFAULT_AVATAR);
            }
            U32 index;
            if (gAgentWearables.getWearableIndex(wearable, index))
            {
                gAgentAvatarp->setLocalTexture((ETextureIndex)te, image, false, index);
                // CF-CUT(UI): LLVisualParamHint::requestHintUpdates();
                gAgentAvatarp->wearableUpdated(wearable->getType(), false);
            }
            else
            {
                LL_WARNS() << "wearable not found in gAgentWearables" << LL_ENDL;
            }
        }
        else if (name == "revert")
        {
            const S64 type = getInt(o, "type", -1);
            if (type >= 0 && type < LLWearableType::WT_COUNT)
            {
                gAgentWearables.revertWearable((LLWearableType::EType)type, static_cast<U32>(getInt(o, "index", 0)));
            }
        }
        else if (name == "save_values")
        {
            if (LLViewerWearable* wearable = wearableOf(o))
            {
                wearable->saveValues();
            }
        }
        else if (name == "save_wearable")
        {
            const S64 type = getInt(o, "type", -1);
            const U32 index = static_cast<U32>(getInt(o, "index", 0));
            if (type < 0 || type >= LLWearableType::WT_COUNT)
            {
                return;
            }
            gAgentWearables.saveWearable((LLWearableType::EType)type, index, true, getStr(o, "name"));
            const LLViewerWearable* saved = gAgentWearables.getViewerWearable((LLWearableType::EType)type, index);
            json::object e;
            e["ev"] = "saved";
            e["type"] = type;
            e["index"] = index;
            e["ok"] = saved != nullptr;
            e["asset_id"] = saved ? saved->getAssetID().asString() : std::string();
            push(std::move(e));
        }
        else if (name == "save_wearable_as")
        {
            // API 74: LLPanelEditWearable::saveChanges(force_save_as): the COF link goes, then
            // LLAgentWearables::saveWearableAs (a new inventory item; the editor keeps the wearable)
            const S64 type = getInt(o, "type", -1);
            const U32 index = static_cast<U32>(getInt(o, "index", 0));
            if (type < 0 || type >= LLWearableType::WT_COUNT || !isAgentAvatarValid())
            {
                return;
            }
            if (LLViewerWearable* wearable = gAgentWearables.getViewerWearable((LLWearableType::EType)type, index))
            {
                LLAppearanceMgr::instance().removeCOFItemLinks(wearable->getItemID(), gAgentAvatarp->mEndCustomizeCallback);
            }
            gAgentWearables.saveWearableAs((LLWearableType::EType)type, index, getStr(o, "name"), getStr(o, "description"), false);
        }
        else if (!cf::outfit_bridge::runOp(name, o))     // API 72: the outfit ops (client/cf_outfit_bridge.cpp)
        {
            LL_WARNS("Wearable") << "unknown wearable op " << name << LL_ENDL;
        }
    }

    void startWorker()
    {
        if (!gWorker.done.load(std::memory_order_acquire) || gPending.empty())
        {
            return;
        }
        if (gWorker.thread.joinable())
        {
            gWorker.thread.join();
        }
        auto first = gPending.begin();
        gWorker.job = std::move(first->second);
        gPending.erase(first);
        gWorker.job->key.generate();
        gWorker.done.store(false, std::memory_order_release);
        Composite* job = gWorker.job.get();
        gWorker.thread = std::thread([job]()
        {
            const S32 flags = cf::textures::analyzeAlpha(job->rgba.data(), job->width, job->height);
            cf::textures::emitTexture(job->key.asString(), job->key, job->rgba.data(), job->width, job->height, 4, flags);
            job->rgba.clear();
            job->rgba.shrink_to_fit();
            gWorker.done.store(true, std::memory_order_release);
        });
    }
}

// ---- library thread ---------------------------------------------------------------------------------------------

void init()
{
}

void tick()
{
    std::vector<std::string> ops;
    gOps.drain([&ops](std::string& op) { ops.push_back(std::move(op)); });
    for (const std::string& op : ops)
    {
        runOp(op);
    }

    // a local composite was sent: the appearance names it from now on (its texture event is already queued)
    if (gWorker.job && gWorker.done.load(std::memory_order_acquire))
    {
        if (gWorker.thread.joinable())
        {
            gWorker.thread.join();
        }
        if (gHolding && gWorker.job->baked >= 0 && gWorker.job->baked < BAKED_NUM_INDICES)
        {
            gLocal[gWorker.job->baked] = gWorker.job->key;
            gSelfDirty = true;
        }
        else
        {
            releaseLocalComposite(gWorker.job->key);
        }
        gWorker.job.reset();
    }
    startWorker();

    // API 72: set_worn's asset loads, the attachments / RLVa snapshots
    cf::outfit_bridge::tick();

    // the worn list, when it changed
    const F64 now = LLTimer::getTotalSeconds();
    if (now - gLastWornCheck >= 0.25)
    {
        gLastWornCheck = now;
        if (isAgentAvatarValid())
        {
            std::string worn = wornJson();
            if (worn != gLastWorn)
            {
                gLastWorn = worn;
                gEvents.push(std::move(worn));
            }
        }
    }
}

bool holdingSelf()
{
    return gHolding;
}

bool takeSelfAppearanceDirty()
{
    const bool dirty = gSelfDirty;
    gSelfDirty = false;
    return dirty;
}

LLUUID localComposite(S32 baked_index)
{
    return (baked_index >= 0 && baked_index < BAKED_NUM_INDICES) ? gLocal[baked_index] : LLUUID::null;
}

void releaseLocalComposite(const LLUUID& id)
{
    if (id.isNull())
    {
        return;
    }
    Event event;
    event.type = CF_EVENT_TEXTURE_RELEASED;
    event.text = id.asString();
    events().push(std::move(event));
}

void onLocalComposite(S32 baked_index, const std::vector<U8>& rgba, S32 width, S32 height)
{
    if (!gHolding || width <= 0 || height <= 0 || rgba.size() < static_cast<size_t>(width) * height * 4)
    {
        return;
    }
    auto composite = std::make_unique<Composite>();
    composite->baked = baked_index;
    composite->rgba = rgba;
    composite->width = width;
    composite->height = height;
    gPending[baked_index] = std::move(composite);   // a newer one replaces one not yet sent
    startWorker();
}

void pushEvent(std::string json)
{
    gEvents.push(std::move(json));
}

// ---- any thread -------------------------------------------------------------------------------------------------

int32_t poll(char* buffer, int32_t capacity)
{
    return gEvents.poll(buffer, capacity);
}

void op(const char* json)
{
    if (json)
    {
        gOps.push(std::string(json));
    }
}
}
}
