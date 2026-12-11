/*
 * libcrystalfrost - avatar export (see cf_avatar_export.h).
 *
 * getLinkSet(), addPrim() and exportTexture() are Firestorm's FSFloaterObjectExport code (fsfloaterexport.cpp,
 * Cinder Roxley), with the floater, the selection UI and the prim-contents download cut. What differs
 * (CF-DEVIATION):
 *  - the selection is every attachment the avatar wears, selected here (Firestorm exports the edit selection);
 *  - textures come whole from the asset service (gAssetStorage, the ViewerAsset capability) instead of the
 *    texture cache, which in this library holds only what the renderer asked for;
 *  - the worn wearables are added: their asset text under "asset" (type bodypart/clothing) and their ids in
 *    "cf_wearables", with their textures. Firestorm's importer ignores both; ours (cf_avatar_import.cpp) wears them.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_avatar_export.h"

#include "fscommon.h"
#include "fsexportperms.h"
#include "llagent.h"
#include "llagentdata.h"
#include "llagentwearables.h"
#include "llavatarnamecache.h"
#include "llcallbacklist.h"
#include "lldir.h"
#include "llfilesystem.h"
#include "llinventorymodel.h"
#include "llsdserialize.h"
#include "llsdutil.h"
#include "llsdutil_math.h"
#include "llselectmgr.h"
#include "llversioninfo.h"
#include "llviewerassetstorage.h"
#include "llviewercontrol.h"
#include "llviewerjointattachment.h"
#include "llviewernetwork.h"
#include "llviewerobjectlist.h"
#include "llviewerpartsource.h"
#include "llviewerwearable.h"
#include "llvoavatarself.h"
#include "llvovolume.h"

#include <boost/algorithm/string.hpp>
#include <boost/regex.hpp>

#include <ctime>
#include <set>
#include <sstream>

namespace
{
    constexpr F32 MAX_SELECT_WAIT_TIME = 20.f;  // ObjectProperties for the worn attachments
    constexpr F32 MAX_TEXTURE_WAIT_TIME = 60.f; // with no texture arriving

    class AvatarExport
    {
    public:
        enum State { IDLE, SELECTING, TEXTURE_DOWNLOAD };

        bool busy() const { return mState != IDLE; }
        void start();

    private:
        static void onIdle(void* self) { static_cast<AvatarExport*>(self)->onIdle(); }
        void onIdle();
        void build();
        void addWearables();
        void finish();
        void stopIdle();

        LLSD getLinkSet(LLSelectNode* node);
        void addPrim(LLViewerObject* object, bool root);
        bool exportTexture(const LLUUID& texture_id);
        static void onTextureLoaded(const LLUUID& id, LLAssetType::EType type, void* user_data, S32 status,
                                    LLExtStat ext_status);

        State mState = IDLE;
        LLSD mManifest;
        std::string mFilename;
        std::set<LLUUID> mRoots;
        std::map<LLUUID, bool> mTextureChecked;
        struct TextureInfo { std::string name, description; };
        std::map<LLUUID, TextureInfo> mRequestedTexture;
        LLFrameTimer mWaitTimer;
        size_t mLastRequest = 0;
        bool mExported = false;
        bool mAborted = false;
        U32 mGeneration = 0;

        // report
        S32 mPrims = 0, mDefaultPrims = 0, mWearables = 0, mTextures = 0;
        std::vector<std::string> mSkipped;
        std::set<LLUUID> mFailedTextures;
    };

    AvatarExport sExport;

    std::string date_string(const char* format)
    {
        time_t rawtime;
        time(&rawtime);
        char buf[64];
        strftime(buf, sizeof(buf), format, gmtime(&rawtime));
        return buf;
    }

    void report(const std::string& msg)
    {
        LL_INFOS("export") << msg << LL_ENDL;
        FSCommon::report_to_nearby_chat(msg);
    }
}

// seams/chatbar_as_cmdline.h: false when the line was one of our commands (consumed, not sent as chat)
bool cf_cmd_line_chat(std::string_view text)
{
    auto command = [&text](std::string_view name) -> bool
    {
        return text.size() >= name.size() && LLStringUtil::compareInsensitive(std::string(text.substr(0, name.size())), std::string(name)) == 0
               && (text.size() == name.size() || text[name.size()] == ' ');
    };
    if (command("/exportavatar"))
    {
        cf::avatar_export::start(text.substr(std::min(text.size(), std::string_view("/exportavatar").size())));
        return false;
    }
    if (command("/importavatar"))
    {
        cf::avatar_export::startImport();
        return false;
    }
    return true;
}

std::string cf::avatar_export::exportDir()
{
    return gDirUtilp->getOSUserAppDir() + gDirUtilp->getDirDelimiter() + "exports";
}

void cf::avatar_export::start(std::string_view args)
{
    if (sExport.busy())
    {
        report("Avatar export is already running.");
        return;
    }

    std::vector<std::string> words;
    const std::string text(args);
    boost::split(words, text, boost::is_any_of(" ,;"), boost::token_compress_on);
    std::string keys;
    for (const std::string& word : words)
    {
        if (LLUUID::validate(word))
        {
            keys += (keys.empty() ? "" : ",") + word;
        }
        else if (!word.empty())
        {
            report("Not a creator key, ignored: " + word);
        }
    }
    if (!keys.empty())
    {
        gSavedSettings.setString("CFExportAllowedCreators", keys);
    }
    if (LLGridManager::getInstance()->isInSecondLife() && !gSavedSettings.getString("CFExportAllowedCreators").empty())
    {
        // LL's Third-Party Viewer Policy 2.b: Second Life exports only what you created
        report("In Second Life only what you created is exported; other creators' keys are ignored.");
    }
    sExport.start();
}

void AvatarExport::start()
{
    if (!isAgentAvatarValid())
    {
        report("Avatar export: no avatar yet.");
        return;
    }

    mManifest.clear();
    mRoots.clear();
    mTextureChecked.clear();
    mRequestedTexture.clear();
    mSkipped.clear();
    mFailedTextures.clear();
    mExported = mAborted = false;
    mPrims = mDefaultPrims = mWearables = mTextures = 0;
    ++mGeneration;

    LLSelectMgr::getInstance()->deselectAll();
    for (const auto& [id, attachment] : gAgentAvatarp->mAttachmentPoints)
    {
        if (!attachment)
        {
            continue;
        }
        for (const LLPointer<LLViewerObject>& object : attachment->mAttachedObjects)
        {
            if (object.notNull() && !object->isDead())
            {
                mRoots.insert(object->getID());
                LLSelectMgr::getInstance()->selectObjectAndFamily(object.get(), true, true);
            }
        }
    }

    report(llformat("Avatar export: reading %d attachments...", (S32)mRoots.size()));
    mState = SELECTING;
    mWaitTimer.start();
    gIdleCallbacks.addFunction(onIdle, this);
}

void AvatarExport::onIdle()
{
    if (gDisconnected)
    {
        stopIdle();
        mState = IDLE;
        return;
    }

    switch (mState)
    {
    case SELECTING:
    {
        // wait for every selected prim's ObjectProperties (mValid)
        S32 total = 0, valid = 0;
        for (LLObjectSelection::iterator it = LLSelectMgr::getInstance()->getSelection()->begin();
             it != LLSelectMgr::getInstance()->getSelection()->end(); ++it)
        {
            ++total;
            valid += (*it)->mValid ? 1 : 0;
        }
        if (valid < total && mWaitTimer.getElapsedTimeF32() < MAX_SELECT_WAIT_TIME)
        {
            return;
        }
        if (valid < total)
        {
            report(llformat("Avatar export: %d of %d prims sent no properties; they export as plain boxes.",
                            total - valid, total));
        }
        build();
        break;
    }
    case TEXTURE_DOWNLOAD:
        if (mRequestedTexture.empty())
        {
            finish();
        }
        else if (mLastRequest != mRequestedTexture.size())
        {
            mWaitTimer.start();
            mLastRequest = mRequestedTexture.size();
        }
        else if (mWaitTimer.getElapsedTimeF32() > MAX_TEXTURE_WAIT_TIME)
        {
            for (const auto& [id, info] : mRequestedTexture)
            {
                mFailedTextures.insert(id);
            }
            mRequestedTexture.clear();
            finish();
        }
        break;
    default:
        break;
    }
}

void AvatarExport::build()
{
    mManifest["format_version"] = OXP_FORMAT_VERSION;
    mManifest["client"] = LLVersionInfo::getInstance()->getChannel() + " " + LLVersionInfo::getInstance()->getVersion() /* getChannelAndVersion, not in the seam */;
    mManifest["creation_date"] = date_string("%Y-%m-%d");
    mManifest["author"] = gAgentUsername.empty() ? std::string("Unknown") : gAgentUsername;
    mManifest["grid"] = LLGridManager::getInstance()->getGridLabel();
    mManifest["cf_avatar"] = true;

    // the worn attachments: each selected root that is one of ours
    LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getSelection();
    for (LLObjectSelection::root_iterator it = selection->root_begin(); it != selection->root_end(); ++it)
    {
        LLSelectNode* node = *it;
        if (node && node->getObject() && mRoots.count(node->getObject()->getID()))
        {
            mManifest["linkset"].append(getLinkSet(node));
        }
    }

    addWearables();
    LLSelectMgr::getInstance()->deselectAll();

    mLastRequest = mRequestedTexture.size();
    mWaitTimer.start();
    mState = TEXTURE_DOWNLOAD;
    if (!mRequestedTexture.empty())
    {
        report(llformat("Avatar export: downloading %d textures...", (S32)mRequestedTexture.size()));
    }
}

// fsfloaterexport.cpp, verbatim
LLSD AvatarExport::getLinkSet(LLSelectNode* node)
{
    LLSD linkset;
    LLViewerObject* object = node->getObject();
    LLUUID object_id = object->getID();

    // root prim
    linkset.append(object_id);
    addPrim(object, true);

    // child prims
    LLViewerObject::const_child_list_t& child_list = object->getChildren();
    for (LLViewerObject::child_list_t::const_iterator iter = child_list.begin();
         iter != child_list.end(); ++iter)
    {
        LLViewerObject* child = *iter;
        linkset.append(child->getID());
        addPrim(child, false);
    }

    return linkset;
}

// fsfloaterexport.cpp (report counters added; FSExportContents (prim inventory) CF-CUT(EXPORT): appearance only)
void AvatarExport::addPrim(LLViewerObject* object, bool root)
{
    LLSD prim;
    LLUUID object_id = object->getID();
    bool default_prim = true;

    struct f : public LLSelectedNodeFunctor
    {
        LLUUID mID;
        f(const LLUUID& id) : mID(id) {}
        virtual bool apply(LLSelectNode* node)
        {
            return (node->getObject() && node->getObject()->mID == mID);
        }
    } func(object_id);

    LLSelectNode* node = LLSelectMgr::getInstance()->getSelection()->getFirstNode(&func);
    default_prim = (!FSExportPermsCheck::canExportNode(node, false));
    ++mPrims;

    if (root)
    {
        if (object->isAttachment())
        {
            prim["attachment_point"] = ATTACHMENT_ID_FROM_STATE(object->getAttachmentState());
        }
    }
    else
    {
        LLViewerObject* parent_object = (LLViewerObject*)object->getParent();
        prim["parent"] = parent_object->getID();
    }
    prim["position"] = object->getPosition().getValue();
    prim["scale"] = object->getScale().getValue();
    prim["rotation"] = ll_sd_from_quaternion(object->getRotation());

    if (default_prim)
    {
        LL_DEBUGS("export") << object_id.asString() << " failed export check. Using default prim" << LL_ENDL;
        ++mDefaultPrims;
        if (node && node->mValid)
        {
            LLUUID creator = node->mPermissions->getCreator();
            mSkipped.push_back(llformat("prim \"%s\" (creator %s)", node->mName.c_str(),
                                        creator.isNull() ? "none" : creator.asString().c_str()));
        }
        prim["flags"] = ll_sd_from_U32((U32)0);
        prim["volume"]["path"] = LLPathParams().asLLSD();
        prim["volume"]["profile"] = LLProfileParams().asLLSD();
        prim["material"] = (S32)LL_MCODE_WOOD;
    }
    else
    {
        mExported = true;
        prim["flags"] = ll_sd_from_U32(object->getFlags());
        prim["volume"]["path"] = object->getVolume()->getParams().getPathParams().asLLSD();
        prim["volume"]["profile"] = object->getVolume()->getParams().getProfileParams().asLLSD();
        prim["material"] = (S32)object->getMaterial();
        if (object->getClickAction() != 0)
        {
            prim["clickaction"] = (S32)object->getClickAction();
        }

        LLVOVolume *volobjp = NULL;
        if (object->getPCode() == LL_PCODE_VOLUME)
        {
            volobjp = (LLVOVolume *)object;
        }
        if(volobjp)
        {
            if(volobjp->isSculpted())
            {
                const LLSculptParams *sculpt_params = object->getSculptParams();
                if (sculpt_params)
                {
                    if(volobjp->isMesh())
                    {
                        if (!mAborted)
                        {
                            mAborted = true;
                        }
                        return;
                    }
                    else
                    {
                        if (exportTexture(sculpt_params->getSculptTexture()))
                        {
                            prim["sculpt"] = sculpt_params->asLLSD();
                        }
                        else
                        {
                            LLSculptParams default_sculpt;
                            prim["sculpt"] = default_sculpt.asLLSD();
                        }
                    }
                }
            }

            if(volobjp->isFlexible())
            {
                const LLFlexibleObjectData *flexible_param_block = object->getFlexibleObjectData();
                if (flexible_param_block)
                {
                    prim["flexible"] = flexible_param_block->asLLSD();
                }
            }

            if (volobjp->getIsLight())
            {
                const LLLightParams *light_param_block = object->getLightParams();
                if (light_param_block)
                {
                    prim["light"] = light_param_block->asLLSD();
                }
            }

            if (volobjp->hasLightTexture())
            {
                const LLLightImageParams* light_image_param_block = object->getLightImageParams();
                if (light_image_param_block)
                {
                    prim["light_texture"] = light_image_param_block->asLLSD();
                }
            }

        }

        if(object->isParticleSource())
        {
            LLViewerPartSourceScript* partSourceScript = object->getPartSourceScript();
            prim["particle"] = partSourceScript->mPartSysData.asLLSD();
            if (!exportTexture(partSourceScript->mPartSysData.mPartImageID))
            {
                prim["particle"]["PartImageID"] = LLUUID::null.asString();
            }
        }

        U8 texture_count = object->getNumTEs();
        for(U8 i = 0; i < texture_count; ++i)
        {
            LLTextureEntry *checkTE = object->getTE(i);
            LL_DEBUGS("export") << "Checking texture number " << (S32)i
                << ", ID " << checkTE->getID() << LL_ENDL;
            if (FSCommon::isDefaultTexture(checkTE->getID()))   // <FS:CR> Check against default textures
            {
                LL_DEBUGS("export") << "...is a default texture." << LL_ENDL;
                prim["texture"].append(checkTE->asLLSD());
            }
            else if (exportTexture(checkTE->getID()))
            {
                LL_DEBUGS("export") << "...export check passed." << LL_ENDL;
                prim["texture"].append(checkTE->asLLSD());
            }
            else
            {
                LL_DEBUGS("export") << "...export check failed." << LL_ENDL;
                // CF-DEVIATION: Firestorm sets the wood texture on the live TE itself (checkTE->setID), which
                // repaints the worn attachment; the copy keeps the avatar as it is
                LLTextureEntry te(*checkTE);
                te.setID(LL_DEFAULT_WOOD_UUID); // TODO: use user option of default texture.
                prim["texture"].append(te.asLLSD());
            }

            // [FS:CR] Materials support
            if (checkTE->getMaterialParams().notNull())
            {
                LL_DEBUGS("export") << "found materials. Checking permissions..." << LL_ENDL;
                LLSD params = checkTE->getMaterialParams().get()->asLLSD();
                /// *TODO: Feeling lazy so I made it check both. This is incorrect and needs to be expanded
                /// to retain exportable textures not just failing both when one is non-exportable (or unset).
                if (exportTexture(params["NormMap"].asUUID()) &&
                    exportTexture(params["SpecMap"].asUUID()))
                {
                    LL_DEBUGS("export") << "...passed check." << LL_ENDL;
                    prim["materials"].append(params);
                }
            }
        }

        if (!object->getPhysicsShapeUnknown())
        {
            prim["ExtraPhysics"]["PhysicsShapeType"] = (S32)object->getPhysicsShapeType();
            prim["ExtraPhysics"]["Density"] = (F64)object->getPhysicsDensity();
            prim["ExtraPhysics"]["Friction"] = (F64)object->getPhysicsFriction();
            prim["ExtraPhysics"]["Restitution"] = (F64)object->getPhysicsRestitution();
            prim["ExtraPhysics"]["GravityMultiplier"] = (F64)object->getPhysicsGravity();
        }

        prim["name"] = node->mName;
        prim["description"] = node->mDescription;
        prim["creation_date"] = ll_sd_from_U64(node->mCreationDate);

        LLAvatarName avatar_name;
        LLUUID creator_id = node->mPermissions->getCreator();
        if (creator_id.notNull())
        {
            prim["creator_id"] = creator_id;
            if (LLAvatarNameCache::get(creator_id, &avatar_name))
            {
                prim["creator_name"] = avatar_name.asLLSD();
            }
        }
        LLUUID owner_id = node->mPermissions->getOwner();
        if (owner_id.notNull())
        {
            prim["owner_id"] = owner_id;
            if (LLAvatarNameCache::get(owner_id, &avatar_name))
            {
                prim["owner_name"] = avatar_name.asLLSD();
            }
        }
        LLUUID group_id = node->mPermissions->getGroup();
        if (group_id.notNull())
        {
            prim["group_id"] = group_id;
            if (LLAvatarNameCache::get(group_id, &avatar_name))
            {
                prim["group_name"] = avatar_name.asLLSD();
            }
        }
        LLUUID last_owner_id = node->mPermissions->getLastOwner();
        if (last_owner_id.notNull())
        {
            prim["last_owner_id"] = last_owner_id;
            if (LLAvatarNameCache::get(last_owner_id, &avatar_name))
            {
                prim["last_owner_name"] = avatar_name.asLLSD();
            }
        }
        prim["base_mask"] = ll_sd_from_U32(node->mPermissions->getMaskBase());
        prim["owner_mask"] = ll_sd_from_U32(node->mPermissions->getMaskOwner());
        prim["group_mask"] = ll_sd_from_U32(node->mPermissions->getMaskGroup());
        prim["everyone_mask"] = ll_sd_from_U32(node->mPermissions->getMaskEveryone());
        prim["next_owner_mask"] = ll_sd_from_U32(node->mPermissions->getMaskNextOwner());

        prim["sale_info"] = node->mSaleInfo.asLLSD();
        prim["touch_name"] = node->mTouchName;
        prim["sit_name"] = node->mSitName;
    }

    mManifest["prim"][object_id.asString()] = prim;
}

// fsfloaterexport.cpp; the download is gAssetStorage's (see the top of this file)
bool AvatarExport::exportTexture(const LLUUID& texture_id)
{
    if(texture_id.isNull())
    {
        LL_WARNS("export") << "Attempted to export NULL texture." << LL_ENDL;
        return false;
    }

    if (mTextureChecked.count(texture_id) != 0)
    {
        return mTextureChecked[texture_id];
    }

    if (gAssetStorage->hasLocalAsset(texture_id, LLAssetType::AT_TEXTURE))
    {
        LL_DEBUGS("export") << "Texture " << texture_id.asString() << " is local static." << LL_ENDL;
        // no need to save the texture data as the viewer already has it in a local file.
        mTextureChecked[texture_id] = true;
        return true;
    }

    // CF-CUT(TEXTURE): the J2C comment check (imagep->mComment["a"]): not kept by the texture seam
    std::string name;
    std::string description;
    bool texture_export = FSExportPermsCheck::canExportAsset(texture_id, &name, &description);

    mTextureChecked[texture_id] = texture_export;

    if (!texture_export)
    {
        LL_DEBUGS("export") << "Texture " << texture_id << " failed export check." << LL_ENDL;
        mFailedTextures.insert(texture_id);
        return false;
    }

    LL_DEBUGS("export") << "Loading image texture " << texture_id << LL_ENDL;
    mRequestedTexture[texture_id].name = name;
    mRequestedTexture[texture_id].description = description;
    gAssetStorage->getAssetData(texture_id, LLAssetType::AT_TEXTURE, &AvatarExport::onTextureLoaded,
                                (void*)(uintptr_t)mGeneration, true);
    return true;
}

// static
void AvatarExport::onTextureLoaded(const LLUUID& id, LLAssetType::EType type, void* user_data, S32 status,
                                   LLExtStat ext_status)
{
    AvatarExport& self = sExport;
    if ((U32)(uintptr_t)user_data != self.mGeneration || !self.mRequestedTexture.count(id))
    {
        return; // an earlier export's
    }

    LLFileSystem file(id, LLAssetType::AT_TEXTURE);
    const S32 size = status == 0 ? file.getSize() : 0;
    if (size > 0)
    {
        LLSD::Binary data(size);
        file.read(data.data(), size);
        // FSFloaterObjectExport::saveFormattedImage
        LLSD& asset = self.mManifest["asset"][id.asString()];
        asset["name"] = self.mRequestedTexture[id].name;
        asset["description"] = self.mRequestedTexture[id].description;
        asset["type"] = LLAssetType::lookup(LLAssetType::AT_TEXTURE);
        asset["data"] = data;
        ++self.mTextures;
    }
    else
    {
        LL_WARNS("export") << "Texture " << id << " download failed, status " << status << LL_ENDL;
        self.mFailedTextures.insert(id);
    }
    self.mRequestedTexture.erase(id);
}

// CF: the worn wearables, as their asset text (LLWearable::exportStream, the format the asset service stores)
void AvatarExport::addWearables()
{
    static const boost::regex uuid_pattern("[[:xdigit:]]{8}(-[[:xdigit:]]{4}){3}-[[:xdigit:]]{12}");
    for (S32 type = LLWearableType::WT_SHAPE; type < LLWearableType::WT_COUNT; ++type)
    {
        const auto wtype = (LLWearableType::EType)type;
        for (U32 i = 0; i < gAgentWearables.getWearableCount(wtype); ++i)
        {
            LLViewerWearable* wearable = gAgentWearables.getViewerWearable(wtype, i);
            if (!wearable)
            {
                continue;
            }
            const LLUUID creator = wearable->getPermissions().getCreator();
            const LLViewerInventoryItem* item = gInventory.getItem(gAgentWearables.getWearableItemID(wtype, i));
            const std::string name = item ? item->getName() : wearable->getName();
            if (!cf::exportperms::creatorAllowed(creator))
            {
                mSkipped.push_back(llformat("%s \"%s\" (creator %s)", wearable->getTypeName().c_str(), name.c_str(),
                                            creator.isNull() ? "none" : creator.asString().c_str()));
                continue;
            }

            std::ostringstream out;
            wearable->exportStream(out);
            std::string asset = out.str();

            // its textures (as FSFloaterImport::processPrim finds them: the uuids after "textures")
            const auto position = asset.rfind("textures");
            if (position != std::string::npos)
            {
                boost::sregex_iterator m1(asset.begin() + position, asset.end(), uuid_pattern), m2;
                for (; m1 != m2; ++m1)
                {
                    const LLUUID texture_id(m1->str());
                    if (!FSCommon::isDefaultTexture(texture_id) && texture_id != IMG_DEFAULT_AVATAR)
                    {
                        exportTexture(texture_id);
                    }
                }
            }

            const LLUUID asset_id = LLUUID::generateNewID();
            LLSD& entry = mManifest["asset"][asset_id.asString()];
            entry["name"] = name;
            entry["description"] = wearable->getDescription();
            entry["type"] = LLAssetType::lookup(LLWearableType::getInstance()->getAssetType(wtype));
            entry["data"] = LLSD::Binary(asset.begin(), asset.end());
            mManifest["cf_wearables"].append(asset_id);
            ++mWearables;
        }
    }
}

void AvatarExport::stopIdle()
{
    gIdleCallbacks.deleteFunction(onIdle, this);
    mWaitTimer.stop();
}

void AvatarExport::finish()
{
    stopIdle();
    mState = IDLE;

    // a texture that never came: Firestorm's importer skips a missing asset and keeps the texture id
    for (const LLUUID& id : mFailedTextures)
    {
        mSkipped.push_back("texture " + id.asString());
    }

    const std::string dir = cf::avatar_export::exportDir();
    LLFile::mkdir(dir);
    mFilename = dir + gDirUtilp->getDirDelimiter() + "avatar-" + date_string("%Y%m%d-%H%M%S") + ".oxp";

    llofstream file;
    file.open(mFilename.c_str(), std::ios_base::out | std::ios_base::binary);
    std::string zip_data = zip_llsd(mManifest);
    file.write(zip_data.data(), zip_data.size());
    file.close();

    // the report, also beside the file
    std::ostringstream text;
    text << "Avatar export: " << mManifest["linkset"].size() << " attachments (" << mPrims << " prims";
    if (mDefaultPrims)
    {
        text << ", " << mDefaultPrims << " as plain boxes";
    }
    text << "), " << mWearables << " wearables, " << mTextures << " textures.";
    if (mAborted)
    {
        text << " Mesh was found and left out (.oxp has no mesh).";
    }
    std::string summary = text.str();
    llofstream log;
    log.open((mFilename + ".txt").c_str(), std::ios_base::out);
    log << summary << "\nAllowed creators: you"
        << (LLGridManager::getInstance()->isInSecondLife() ? std::string() : ", " + gSavedSettings.getString("CFExportAllowedCreators"))
        << "\n";
    for (const std::string& line : mSkipped)
    {
        log << "Skipped: " << line << "\n";
    }
    log.close();

    report(summary);
    if (!mSkipped.empty())
    {
        report(llformat("%d items or textures failed the permission check or download; listed in %s.txt",
                        (S32)mSkipped.size(), mFilename.c_str()));
    }
    report("Saved to " + mFilename);
}
