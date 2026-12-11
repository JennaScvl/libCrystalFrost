/**
 * libcrystalfrost port of newview/llviewermenufile.{h,cpp}: the File menu's uploads (single and bulk files, models,
 * materials) and their file picker, verbatim with marked cuts. LLFilePickerThread ran the system's file dialog on
 * a thread of its own; here the renderer opens it on a thread it spawns (port/cf_file_picker.h), so
 * LLFilePickerReplyThread only asks and calls back on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
/**
 * @file llviewermenufile.cpp
 * @brief "File" menu in the main menu bar.
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "cf_upload_model.h"

#include "llviewermenufile.h"
#include "cf_file_picker.h"   // libcrystalfrost: the renderer's file picker
#include <memory>

// project includes
#include "llagent.h"
#include "llagentbenefits.h"
#include "llagentcamera.h"
#include "llfilepicker.h"
#include "llfloaterreg.h"
// CF-CUT(UI): #include "llbuycurrencyhtml.h" (buying L$)
#include "llfloatermap.h"
#include "llfloatermodelpreview.h"
#include "llmaterialeditor.h"
#include "llfloaterperms.h"
// CF-CUT(UI): #include "llfloatersnapshot.h" (the snapshot floater)
// CF-CUT(UI): #include "llfloatersimplesnapshot.h" (the snapshot floater)
#include "llimage.h"
#include "llimagebmp.h"
#include "llimagepng.h"
#include "llimagej2c.h"
#include "llimagejpeg.h"
#include "llimagetga.h"
#include "llinventorymodel.h"   // gInventory
// CF-CUT(UI): #include "llpluginclassmedia.h" (media plugins)
#include "llresourcedata.h"
#include "llstatusbar.h"
// CF-CUT(UI): #include "lltinygltfhelper.h" (GLTF)
#include "lltoast.h"
#include "llviewercontrol.h"    // gSavedSettings
#include "llviewertexturelist.h"
#include "llmeshrepository.h"   // libcrystalfrost: gMeshRepo (newview gets it through other headers)
#include "lluictrlfactory.h"
#include "llviewerinventory.h"
#include "llviewermenu.h"   // gMenuHolder
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
// CF-CUT(UI): #include "llviewerstats.h" (stats)
#include "llviewerwindow.h"
#include "llappviewer.h"
#include "lluploaddialog.h"
#include "lltrans.h"
// CF-CUT(UI): #include "llfloaterbuycurrency.h" (buying L$)
#include "llviewerassetupload.h"

// linden libraries
#include "llfilesystem.h"
#include "llnotificationsutil.h"
#include "llsdserialize.h"
#include "llsdutil.h"
#include "llstring.h"
#include "lltransactiontypes.h"
#include "lluuid.h"
#include "llvorbisencode.h"
#include "message.h"

// system libraries
#include <boost/tokenizer.hpp>

#include "llinventorydefines.h"

#include "llviewernetwork.h"

// <FS:Ansariel> FIRE-30632: Bulk Windlight import
#include "llenvironment.h"
#include "llsettingsvo.h"

class LLFileEnableUpload : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        return true;
    }
};

class LLFileEnableUploadModel : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        // CF-PORT-NEXT(MESHUPLOAD): the model upload floater (LLFloaterModelPreview) is not ported: never loading
        // LLFloaterModelPreview* fmp = (LLFloaterModelPreview*) LLFloaterReg::findInstance("upload_model");
        // if (fmp && !fmp->isDead() && fmp->isModelLoading())
        // {
        //     return false;
        // }

        return true;
    }
};

class LLFileEnableUploadMaterial : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (gAgent.getRegionCapability("UpdateMaterialAgentInventory").empty())
        {
            return false;
        }

        return true;
    }
};

class LLMeshEnabled : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        return gSavedSettings.getBOOL("MeshEnabled");
    }
};

class LLMeshUploadVisible : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        return gMeshRepo.meshUploadEnabled();
    }
};

// libcrystalfrost: LLFilePickerThread (getFile, run, runModeless, the modeless callbacks, initClass, cleanupClass,
// clearDead) and LLMediaFilePicker are the renderer's picker here (port/cf_file_picker.h).
void LLFilePickerReplyThread::startPicker(const file_picked_signal_t::slot_type & cb, LLFilePicker::ELoadFilter filter, bool get_multiple, const file_picked_signal_t::slot_type & failure_cb)
{
    auto done = std::make_shared<file_picked_signal_t>();
    done->connect(cb);
    auto failed = std::make_shared<file_picked_signal_t>();
    failed->connect(failure_cb);
    // LLFilePickerReplyThread::notify: the files picked, else the failure signal (with no files)
    cf::file_picker::open(filter, get_multiple,
        [done, filter](const std::vector<std::string>& files) { (*done)(files, filter, LLFilePicker::FFSAVE_ALL); },
        [failed, filter]() { (*failed)(std::vector<std::string>(), filter, LLFilePicker::FFSAVE_ALL); });
}

void LLFilePickerReplyThread::startPicker(const file_picked_signal_t::slot_type & cb, LLFilePicker::ESaveFilter filter, const std::string & proposed_name, const file_picked_signal_t::slot_type & failure_cb)
{
    auto done = std::make_shared<file_picked_signal_t>();
    done->connect(cb);
    auto failed = std::make_shared<file_picked_signal_t>();
    failed->connect(failure_cb);
    cf::file_picker::save(filter, proposed_name,
        [done, filter](const std::vector<std::string>& files) { (*done)(files, LLFilePicker::FFLOAD_ALL, filter); },
        [failed, filter]() { (*failed)(std::vector<std::string>(), LLFilePicker::FFLOAD_ALL, filter); });
}

#if LL_WINDOWS
static std::string SOUND_EXTENSIONS = "wav";
static std::string IMAGE_EXTENSIONS = "tga bmp jpg jpeg png";
static std::string ANIM_EXTENSIONS =  "bvh anim";
static std::string XML_EXTENSIONS = "xml";
static std::string SLOBJECT_EXTENSIONS = "slobject";
#endif
static std::string ALL_FILE_EXTENSIONS = "*.*";
static std::string MODEL_EXTENSIONS = "dae";
static std::string MATERIAL_EXTENSIONS = "gltf glb";

std::string build_extensions_string(LLFilePicker::ELoadFilter filter)
{
    switch(filter)
    {
#if LL_WINDOWS
    case LLFilePicker::FFLOAD_IMAGE:
        return IMAGE_EXTENSIONS;
    case LLFilePicker::FFLOAD_WAV:
        return SOUND_EXTENSIONS;
    case LLFilePicker::FFLOAD_ANIM:
        return ANIM_EXTENSIONS;
    case LLFilePicker::FFLOAD_SLOBJECT:
        return SLOBJECT_EXTENSIONS;
    case LLFilePicker::FFLOAD_MODEL:
        return MODEL_EXTENSIONS;
    case LLFilePicker::FFLOAD_MATERIAL:
        return MATERIAL_EXTENSIONS;
    case LLFilePicker::FFLOAD_XML:
        return XML_EXTENSIONS;
    case LLFilePicker::FFLOAD_ALL:
    case LLFilePicker::FFLOAD_EXE:
        return ALL_FILE_EXTENSIONS;
#endif
    default:
    return ALL_FILE_EXTENSIONS;
    }
}


const bool check_file_extension(const std::string& filename, LLFilePicker::ELoadFilter type)
{
    std::string ext = gDirUtilp->getExtension(filename);

    //strincmp doesn't like NULL pointers
    if (ext.empty())
    {
        std::string short_name = gDirUtilp->getBaseFileName(filename);

        // No extension
        LLSD args;
        args["FILE"] = short_name;
        LLNotificationsUtil::add("NoFileExtension", args);
        return false;
    }
    else
    {
        //so there is an extension
        //loop over the valid extensions and compare to see
        //if the extension is valid

        //now grab the set of valid file extensions
        std::string valid_extensions = build_extensions_string(type);

        bool ext_valid = false;

        typedef boost::tokenizer<boost::char_separator<char> > tokenizer;
        boost::char_separator<char> sep(" ");
        tokenizer tokens(valid_extensions, sep);
        tokenizer::iterator token_iter;

        //now loop over all valid file extensions
        //and compare them to the extension of the file
        //to be uploaded
        for (token_iter = tokens.begin();
            token_iter != tokens.end() && !ext_valid;
            ++token_iter)
        {
            const std::string& cur_token = *token_iter;

            if (cur_token == ext || cur_token == "*.*")
            {
                //valid extension
                //or the acceptable extension is any
                ext_valid = true;
            }
        }//end for (loop over all tokens)

        if (!ext_valid)
        {
            //should only get here if the extension exists
            //but is invalid
            LLSD args;
            args["EXTENSION"] = ext;
            args["VALIDS"] = valid_extensions;
            LLNotificationsUtil::add("InvalidFileExtension", args);
            return false;
        }
    }//end else (non-null extension)
    return true;
}

void upload_single_file(
    const std::vector<std::string>& filenames,
    LLFilePicker::ELoadFilter type,
    const LLUUID& dest)
{
    std::string filename = filenames[0];
    if (!check_file_extension(filename, type)) return;

    if (!filename.empty())
    {
        LLSD args;
        args["filename"] = filename;
        args["dest"] = dest;
        if (type == LLFilePicker::FFLOAD_WAV)
        {
            // pre-qualify wavs to make sure the format is acceptable
            std::string error_msg;
            if (check_for_invalid_wav_formats(filename, error_msg, LLGridManager::instance().isInSecondLife()))
            {
                LL_INFOS() << error_msg << ": " << filename << LL_ENDL;
                LLSD args;
                args["FILE"] = filename;
                args["MAX_LENGTH"] = llformat("%.0f", (LLGridManager::instance().isInSecondLife() ? LLVORBIS_CLIP_MAX_TIME : LLVORBIS_CLIP_MAX_TIME_OPENSIM));
                LLNotificationsUtil::add(error_msg, args);
                return;
            }
            else
            {
                if (!cf::upload::show("upload_sound", args)) LLFloaterReg::showInstance("upload_sound", args);   // libcrystalfrost: the renderer's window (port/cf_upload_model.h)
            }
        }
        if (type == LLFilePicker::FFLOAD_IMAGE)
        {
            if (!cf::upload::show("upload_image", args)) LLFloaterReg::showInstance("upload_image", args);   // libcrystalfrost: the renderer's window (port/cf_upload_model.h)
        }
        if (type == LLFilePicker::FFLOAD_ANIM)
        {
            std::string filename_lc(filename);
            LLStringUtil::toLower(filename_lc);
            if (filename_lc.rfind(".anim") != std::string::npos)
            {
                if (!cf::upload::show("upload_anim_anim", args)) LLFloaterReg::showInstance("upload_anim_anim", args);   // libcrystalfrost: the renderer's window (port/cf_upload_model.h)
            }
            else
            {
                if (!cf::upload::show("upload_anim_bvh", args)) LLFloaterReg::showInstance("upload_anim_bvh", args);   // libcrystalfrost: the renderer's window (port/cf_upload_model.h)
            }
        }
        // <FS:CR> Import Linkset
        if (type == LLFilePicker::FFLOAD_IMPORT)
        {
            LLFloaterReg::showInstance("fs_import", LLSD(filename));
        }
        // </FS:CR> Import Linkset
    }
    return;
}

void do_bulk_upload(std::vector<std::string> filenames, bool allow_2k, const LLUUID& dest)
{
    for (std::vector<std::string>::const_iterator in_iter = filenames.begin(); in_iter != filenames.end(); ++in_iter)
    {
        std::string filename = (*in_iter);

        std::string name = gDirUtilp->getBaseFileName(filename, true);
        std::string asset_name = name;
        LLStringUtil::replaceNonstandardASCII(asset_name, '?');
        LLStringUtil::replaceChar(asset_name, '|', '?');
        LLStringUtil::stripNonprintable(asset_name);
        LLStringUtil::trim(asset_name);

        std::string ext = gDirUtilp->getExtension(filename);
        LLAssetType::EType asset_type;
        U32 codec;
        S32 expected_upload_cost = 0;

        if (LLResourceUploadInfo::findAssetTypeAndCodecOfExtension(ext, asset_type, codec))
        {
            bool resource_upload = false;
            if (asset_type == LLAssetType::AT_TEXTURE)
            {
                resource_upload = true;
            }
            else if (LLAgentBenefitsMgr::current().findUploadCost(asset_type, expected_upload_cost))
            {
                resource_upload = true;
            }

            if (resource_upload)
            {
                if (asset_type == LLAssetType::AT_TEXTURE)
                {
                    std::string exten = gDirUtilp->getExtension(filename);
                    U32         codec = LLImageBase::getCodecFromExtension(exten);

                    // Load the image
                    LLPointer<LLImageFormatted> image = LLImageFormatted::createFromType(codec);
                    if (image.isNull())
                    {
                        LL_WARNS() << "Failed to create image container for " << filename << LL_ENDL;
                        continue;
                    }
                    if (!image->load(filename))
                    {
                        LL_WARNS() << "Failed to load image: " << filename << LL_ENDL;
                        continue;
                    }
                    // Decompress or expand it in a raw image structure
                    LLPointer<LLImageRaw> raw_image = new LLImageRaw;
                    if (!image->decode(raw_image, 0.0f))
                    {
                        LL_WARNS() << "Failed to decode image: " << filename << LL_ENDL;
                        continue;
                    }
                    // Check the image constraints
                    if ((image->getComponents() != 3) && (image->getComponents() != 4))
                    {
                        LL_WARNS() << "Attempted to upload a texture that has " << image->getComponents()
                                   << " components, but only 3 (RGB) or 4 (RGBA) are allowed." << LL_ENDL;
                        continue;
                    }
                    // Downscale images to fit the max_texture_dimensions_*, or 1024 if allow_2k is false
                    S32 max_width  = allow_2k ? gSavedSettings.getS32("max_texture_dimension_X") : 1024;
                    S32 max_height = allow_2k ? gSavedSettings.getS32("max_texture_dimension_Y") : 1024;

                    S32 orig_width  = raw_image->getWidth();
                    S32 orig_height = raw_image->getHeight();

                    if (orig_width > max_width || orig_height > max_height)
                    {
                        // Calculate scale factors
                        F32 width_scale  = (F32)max_width / (F32)orig_width;
                        F32 height_scale = (F32)max_height / (F32)orig_height;
                        F32 scale        = llmin(width_scale, height_scale);

                        // Calculate new dimensions, preserving aspect ratio
                        S32 new_width  = LLImageRaw::contractDimToPowerOfTwo(llclamp((S32)llroundf(orig_width * scale), 4, max_width));
                        S32 new_height = LLImageRaw::contractDimToPowerOfTwo(llclamp((S32)llroundf(orig_height * scale), 4, max_height));

                        if (!raw_image->scale(new_width, new_height))
                        {
                            LL_WARNS() << "Failed to scale image from " << orig_width << "x" << orig_height << " to " << new_width << "x"
                                       << new_height << LL_ENDL;
                            continue;
                        }

                        // Inform the resident about the resized image
                        LLSD subs;
                        subs["[ORIGINAL_WIDTH]"]  = orig_width;
                        subs["[ORIGINAL_HEIGHT]"] = orig_height;
                        subs["[NEW_WIDTH]"]       = new_width;
                        subs["[NEW_HEIGHT]"]      = new_height;
                        subs["[MAX_WIDTH]"]       = max_width;
                        subs["[MAX_HEIGHT]"]      = max_height;
                        LLNotificationsUtil::add("ImageUploadResized", subs);
                    }

                    raw_image->biasedScaleToPowerOfTwo(LLViewerFetchedTexture::MAX_IMAGE_SIZE_DEFAULT);

                    LLTransactionID tid;
                    tid.generate();
                    LLAssetID new_asset_id = tid.makeAssetID(gAgent.getSecureSessionID());

                    LLPointer<LLImageJ2C> formatted = new LLImageJ2C;

                    // <FS:TJ> [FIRE-36296] Bulk uploading small textures should use lossless by default
                    static LLCachedControl<bool> lossless_j2c_upload(gSavedSettings, "LosslessJ2CUpload", true);
                    if (lossless_j2c_upload &&
                        (raw_image->getWidth() * raw_image->getHeight() <= LL_IMAGE_REZ_LOSSLESS_CUTOFF * LL_IMAGE_REZ_LOSSLESS_CUTOFF))
                    {
                        formatted->setReversible(true);
                    }
                    // </FS:TJ>

                    if (formatted->encode(raw_image, 0.0f))
                    {
                        LLFileSystem fmt_file(new_asset_id, LLAssetType::AT_TEXTURE, LLFileSystem::WRITE);
                        fmt_file.write(formatted->getData(), formatted->getDataSize());

                        LLResourceUploadInfo::ptr_t assetUploadInfo = std::make_shared<LLResourceUploadInfo>(
                            tid, LLAssetType::AT_TEXTURE,
                            asset_name,
                            asset_name, 0,
                            LLFolderType::FT_NONE, LLInventoryType::IT_NONE,
                            LLFloaterPerms::getNextOwnerPerms("Uploads"),
                            LLFloaterPerms::getGroupPerms("Uploads"),
                            LLFloaterPerms::getEveryonePerms("Uploads"),
                            LLAgentBenefitsMgr::current().getTextureUploadCost(raw_image->getWidth(), raw_image->getHeight()),
                            dest
                        );

                        upload_new_resource(assetUploadInfo);
                    }
                }
                else
                {
                    LLResourceUploadInfo::ptr_t uploadInfo = std::make_shared<LLNewFileResourceUploadInfo>(
                        filename,
                        asset_name,
                        asset_name, 0,
                        LLFolderType::FT_NONE, LLInventoryType::IT_NONE,
                        LLFloaterPerms::getNextOwnerPerms("Uploads"),
                        LLFloaterPerms::getGroupPerms("Uploads"),
                        LLFloaterPerms::getEveryonePerms("Uploads"),
                        expected_upload_cost,
                        dest);

                    upload_new_resource(uploadInfo);
                }
            }
        }

// CF-PORT-NEXT(MATERIALS):         // gltf does not use normal upload procedure
// CF-PORT-NEXT(MATERIALS):         if (ext == "gltf" || ext == "glb")
// CF-PORT-NEXT(MATERIALS):         {
// CF-PORT-NEXT(MATERIALS):             tinygltf::Model model;
// CF-PORT-NEXT(MATERIALS):             if (LLTinyGLTFHelper::loadModel(filename, model))
// CF-PORT-NEXT(MATERIALS):             {
// CF-PORT-NEXT(MATERIALS):                 S32 materials_in_file = static_cast<S32>(model.materials.size());

// CF-PORT-NEXT(MATERIALS):                 for (S32 i = 0; i < materials_in_file; i++)
// CF-PORT-NEXT(MATERIALS):                 {
// CF-PORT-NEXT(MATERIALS):                     // Todo:
// CF-PORT-NEXT(MATERIALS):                     // 1. Decouple bulk upload from material editor
// CF-PORT-NEXT(MATERIALS):                     // 2. Take into account possiblity of identical textures
// CF-PORT-NEXT(MATERIALS):                     LLMaterialEditor::uploadMaterialFromModel(filename, model, i, dest);
// CF-PORT-NEXT(MATERIALS):                 }
// CF-PORT-NEXT(MATERIALS):             }
// CF-PORT-NEXT(MATERIALS):         }
    }
}

void do_bulk_upload(std::vector<std::string> filenames, bool allow_2k, const LLSD& notification, const LLSD& response, const LLUUID& dest)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if (option != 0)
    {
        // Cancel upload
        return;
    }

    do_bulk_upload(filenames, allow_2k, dest);
}

bool get_bulk_upload_expected_cost(
    const std::vector<std::string>& filenames,
    bool allow_2k,
    S32& total_cost,
    S32& file_count,
    S32& bvh_count,
    S32& textures_2k_count)
{
    total_cost = 0;
    file_count = 0;
    bvh_count = 0;
    textures_2k_count = 0;
    for (std::vector<std::string>::const_iterator in_iter = filenames.begin(); in_iter != filenames.end(); ++in_iter)
    {
        std::string filename = (*in_iter);
        std::string ext = gDirUtilp->getExtension(filename);

        if (ext == "bvh")
        {
            bvh_count++;
        }

        LLAssetType::EType asset_type;
        U32 codec;
        S32 cost;

        if (LLResourceUploadInfo::findAssetTypeAndCodecOfExtension(ext, asset_type, codec))
        {
            if (asset_type == LLAssetType::AT_TEXTURE && allow_2k)
            {
                LLPointer<LLImageFormatted> image_frmted = LLImageFormatted::createFromType(codec);
                if (gDirUtilp->fileExists(filename) && image_frmted && image_frmted->load(filename))
                {
                    S32 biased_width, biased_height;

                    S32 max_width  = allow_2k ? gSavedSettings.getS32("max_texture_dimension_X") : 1024;
                    S32 max_height = allow_2k ? gSavedSettings.getS32("max_texture_dimension_Y") : 1024;

                    S32 orig_width  = image_frmted->getWidth();
                    S32 orig_height = image_frmted->getHeight();

                    if (orig_width > max_width || orig_height > max_height)
                    {
                        // Calculate scale factors
                        F32 width_scale  = (F32)max_width / (F32)orig_width;
                        F32 height_scale = (F32)max_height / (F32)orig_height;
                        F32 scale        = llmin(width_scale, height_scale);

                        // Calculate new dimensions, preserving aspect ratio
                        biased_width = LLImageRaw::contractDimToPowerOfTwo(llclamp((S32)llroundf(orig_width * scale), 4, max_width));
                        biased_height = LLImageRaw::contractDimToPowerOfTwo(llclamp((S32)llroundf(orig_height * scale), 4, max_height));
                    }
                    else
                    {
                        biased_width = LLImageRaw::biasedDimToPowerOfTwo(orig_width, LLViewerFetchedTexture::MAX_IMAGE_SIZE_DEFAULT);
                        biased_height = LLImageRaw::biasedDimToPowerOfTwo(orig_height, LLViewerFetchedTexture::MAX_IMAGE_SIZE_DEFAULT);
                    }

                    total_cost += LLAgentBenefitsMgr::current().getTextureUploadCost(biased_width, biased_height);
                    S32 area = biased_width * biased_height;
                    if (area >= LLAgentBenefits::MIN_2K_TEXTURE_AREA)
                    {
                        textures_2k_count++;
                    }
                    file_count++;
                }
            }
            else if (LLAgentBenefitsMgr::current().findUploadCost(asset_type, cost))
            {
                total_cost += cost;
                file_count++;
            }
        }

// CF-PORT-NEXT(MATERIALS):         if (ext == "gltf" || ext == "glb")
// CF-PORT-NEXT(MATERIALS):         {
// CF-PORT-NEXT(MATERIALS):             tinygltf::Model model;

// CF-PORT-NEXT(MATERIALS):             if (LLTinyGLTFHelper::loadModel(filename, model))
// CF-PORT-NEXT(MATERIALS):             {
// CF-PORT-NEXT(MATERIALS):                 S32 materials_in_file = static_cast<S32>(model.materials.size());

// CF-PORT-NEXT(MATERIALS):                 for (S32 i = 0; i < materials_in_file; i++)
// CF-PORT-NEXT(MATERIALS):                 {
// CF-PORT-NEXT(MATERIALS):                     LLPointer<LLFetchedGLTFMaterial> material = new LLFetchedGLTFMaterial();
// CF-PORT-NEXT(MATERIALS):                     std::string material_name;
// CF-PORT-NEXT(MATERIALS):                     bool decode_successful = LLTinyGLTFHelper::getMaterialFromModel(filename, model, i, material.get(), material_name);

// CF-PORT-NEXT(MATERIALS):                     if (decode_successful)
// CF-PORT-NEXT(MATERIALS):                     {
// CF-PORT-NEXT(MATERIALS):                         // Todo: make it account for possibility of same texture in different
// CF-PORT-NEXT(MATERIALS):                         // materials and even in scope of same material
// CF-PORT-NEXT(MATERIALS):                         if (material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR].notNull() && material->mBaseColorTexture)
// CF-PORT-NEXT(MATERIALS):                         {
// CF-PORT-NEXT(MATERIALS):                             total_cost += LLAgentBenefitsMgr::current().getTextureUploadCost(material->mBaseColorTexture);
// CF-PORT-NEXT(MATERIALS):                         }
// CF-PORT-NEXT(MATERIALS):                         if (material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_METALLIC_ROUGHNESS].notNull() && material->mMetallicRoughnessTexture)
// CF-PORT-NEXT(MATERIALS):                         {
// CF-PORT-NEXT(MATERIALS):                             total_cost += LLAgentBenefitsMgr::current().getTextureUploadCost(material->mMetallicRoughnessTexture);
// CF-PORT-NEXT(MATERIALS):                         }
// CF-PORT-NEXT(MATERIALS):                         if (material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL].notNull() && material->mNormalTexture)
// CF-PORT-NEXT(MATERIALS):                         {
// CF-PORT-NEXT(MATERIALS):                             total_cost += LLAgentBenefitsMgr::current().getTextureUploadCost(material->mNormalTexture);
// CF-PORT-NEXT(MATERIALS):                         }
// CF-PORT-NEXT(MATERIALS):                         if (material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE].notNull() && material->mEmissiveTexture)
// CF-PORT-NEXT(MATERIALS):                         {
// CF-PORT-NEXT(MATERIALS):                             total_cost += LLAgentBenefitsMgr::current().getTextureUploadCost(material->mEmissiveTexture);
// CF-PORT-NEXT(MATERIALS):                         }
// CF-PORT-NEXT(MATERIALS):                         file_count++;
// CF-PORT-NEXT(MATERIALS):                     }
// CF-PORT-NEXT(MATERIALS):                 }
// CF-PORT-NEXT(MATERIALS):             }
// CF-PORT-NEXT(MATERIALS):         }
    }

    return file_count > 0;
}

void upload_bulk(const std::vector<std::string>& filtered_filenames, bool allow_2k, const LLUUID& dest)
{
    S32 expected_upload_cost;
    S32 expected_upload_count;
    S32 bvh_count;
    S32 textures_2k_count;
    if (get_bulk_upload_expected_cost(filtered_filenames, allow_2k, expected_upload_cost, expected_upload_count, bvh_count, textures_2k_count))
    {
        LLSD key;
        key["upload_cost"] = expected_upload_cost;
        key["upload_count"] = expected_upload_count;
        key["has_2k_textures"] = (textures_2k_count > 0);
        key["dest"] = dest;

        // <FS:Ansariel> Check balance before trying to upload
        S32 current_balance = gStatusBar->getBalance();
        if (expected_upload_cost > current_balance)
        {
            LLSD args;
            args["COST"] = expected_upload_cost;
            args["COUNT"] = expected_upload_count;
            args["BALANCE"] = current_balance;
            LLNotificationsUtil::add("NotEnoughMoneyForBulkUpload", args);
            return;
        }
        // </FS:Ansariel>

        LLSD array;
        for (const std::string& str : filtered_filenames)
        {
            array.append(str);
        }
        key["files"] = array;

        LLFloaterReg::showInstance("bulk_upload", key);

        if (filtered_filenames.size() > expected_upload_count)
        {
            if (bvh_count == filtered_filenames.size() - expected_upload_count)
            {
                LLNotificationsUtil::add("DoNotSupportBulkAnimationUpload");
            }
            else
            {
                LLNotificationsUtil::add("BulkUploadIncompatibleFiles");
            }
        }
    }
    else if (bvh_count == filtered_filenames.size())
    {
        LLNotificationsUtil::add("DoNotSupportBulkAnimationUpload");
    }
    else
    {
        LLNotificationsUtil::add("BulkUploadNoCompatibleFiles");
    }

}

void upload_bulk(const std::vector<std::string>& filenames, LLFilePicker::ELoadFilter type, bool allow_2k, const LLUUID& dest)
{
    // TODO:
    // Check user balance for entire cost
    // Charge user entire cost
    // Loop, uploading
    // If an upload fails, refund the user for that one
    //
    // Also fix single upload to charge first, then refund

    // FIXME PREMIUM what about known types that can't be bulk uploaded
    // (bvh)? These will fail in the item by item upload but won't be
    // mentioned in the notification.
    std::vector<std::string> filtered_filenames;
    for (std::vector<std::string>::const_iterator in_iter = filenames.begin(); in_iter != filenames.end(); ++in_iter)
    {
        const std::string& filename = *in_iter;
        if (check_file_extension(filename, type))
        {
            filtered_filenames.push_back(filename);
        }
    }
    upload_bulk(filtered_filenames, allow_2k, dest);
}

class LLFileUploadImage : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (gAgentCamera.cameraMouselook())
        {
            gAgentCamera.changeCameraToDefault();
        }
        LLFilePickerReplyThread::startPicker(boost::bind(&upload_single_file, _1, _2, LLUUID::null), LLFilePicker::FFLOAD_IMAGE, false);
        return true;
    }
};

class LLFileUploadModel : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (LLConvexDecomposition::isFunctional())
        {
            LLFloaterModelPreview::showModelPreview();
        }
        else
        {
            if (gGLManager.mIsApple)
            {
                LLNotificationsUtil::add("ModelUploaderMissingPhysicsApple");
            }
            else
            {
                // TPV?
                LLNotificationsUtil::add("ModelUploaderMissingPhysics");
                LLFloaterModelPreview::showModelPreview();
            }
        }
        return true;
    }
};

class LLFileUploadMaterial : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        LLMaterialEditor::importMaterial();
        return true;
    }
};

class LLFileUploadSound : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (gAgentCamera.cameraMouselook())
        {
            gAgentCamera.changeCameraToDefault();
        }
        LLFilePickerReplyThread::startPicker(boost::bind(&upload_single_file, _1, _2, LLUUID::null), LLFilePicker::FFLOAD_WAV, false);
        return true;
    }
};

class LLFileUploadAnim : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (gAgentCamera.cameraMouselook())
        {
            gAgentCamera.changeCameraToDefault();
        }
        LLFilePickerReplyThread::startPicker(boost::bind(&upload_single_file, _1, _2, LLUUID::null), LLFilePicker::FFLOAD_ANIM, false);
        return true;
    }
};

class LLFileUploadBulk : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (gAgentCamera.cameraMouselook())
        {
            gAgentCamera.changeCameraToDefault();
        }
        LLFilePickerReplyThread::startPicker(boost::bind(&upload_bulk, _1, _2, true, LLUUID::null), LLFilePicker::FFLOAD_ALL, true);
        return true;
    }
};

// <FS:CR> Import Linkset
class FSFileImportLinkset : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        if (gAgentCamera.cameraMouselook())
        {
            gAgentCamera.changeCameraToDefault();
        }
        LLFilePickerReplyThread::startPicker(boost::bind(&upload_single_file, _1, _2, LLUUID::null), LLFilePicker::FFLOAD_IMPORT, false);
        return true;
    }
};
// </FS:CR>

void upload_error(const std::string& error_message, const std::string& label, const std::string& filename, const LLSD& args)
{
    LL_WARNS() << error_message << LL_ENDL;
    LLNotificationsUtil::add(label, args);
    if(LLFile::remove(filename) == -1)
    {
        LL_DEBUGS() << "unable to remove temp file" << LL_ENDL;
    }
    // CF-CUT(UI): LLFilePicker::instance().reset(); (the renderer's picker keeps no files)
}

// CF-PORT-NEXT(UI): class LLFileEnableCloseWindow : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         bool frontmost_fl_exists = (NULL != gFloaterView->getFrontmostClosableFloater());
// CF-PORT-NEXT(UI):         bool frontmost_snapshot_fl_exists = (NULL != gSnapshotFloaterView->getFrontmostClosableFloater());

// CF-PORT-NEXT(UI):         return !LLNotificationsUI::LLToast::isAlertToastShown() && (frontmost_fl_exists || frontmost_snapshot_fl_exists);
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };

// CF-PORT-NEXT(UI): class LLFileCloseWindow : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         bool frontmost_fl_exists = (NULL != gFloaterView->getFrontmostClosableFloater());
// CF-PORT-NEXT(UI):         LLFloater* snapshot_floater = gSnapshotFloaterView->getFrontmostClosableFloater();

// CF-PORT-NEXT(UI):         if(snapshot_floater && (!frontmost_fl_exists || snapshot_floater->hasFocus()))
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             snapshot_floater->closeFloater();
// CF-PORT-NEXT(UI):             if (gFocusMgr.getKeyboardFocus() == NULL)
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 gFloaterView->focusFrontFloater();
// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):         else
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             LLFloater::closeFrontmostFloater();
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):         if (gMenuHolder) gMenuHolder->hideMenus();
// CF-PORT-NEXT(UI):         return true;
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };

// CF-PORT-NEXT(UI): // <FS:Ansariel> FIRE-24125: Add option to close all floaters of a group
// CF-PORT-NEXT(UI): class FSFileEnableCloseWindowGroup : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         bool frontmost_fl_exists = (NULL != gFloaterView->getFrontmostClosableFloater());
// CF-PORT-NEXT(UI):         bool frontmost_snapshot_fl_exists = (NULL != gSnapshotFloaterView->getFrontmostClosableFloater());

// CF-PORT-NEXT(UI):         return !LLNotificationsUI::LLToast::isAlertToastShown() && (frontmost_fl_exists || frontmost_snapshot_fl_exists);
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };

// CF-PORT-NEXT(UI): class FSFileCloseWindowGroup : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         bool frontmost_fl_exists = (NULL != gFloaterView->getFrontmostClosableFloater());
// CF-PORT-NEXT(UI):         LLFloater* snapshot_floater = gSnapshotFloaterView->getFrontmostClosableFloater();

// CF-PORT-NEXT(UI):         if (snapshot_floater && (!frontmost_fl_exists || snapshot_floater->hasFocus()))
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             snapshot_floater->closeFloater();
// CF-PORT-NEXT(UI):             if (gFocusMgr.getKeyboardFocus() == NULL)
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 gFloaterView->focusFrontFloater();
// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):         else
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             auto floaterlist = LLFloaterReg::getAllFloatersInGroup(gFloaterView->getFrontmostClosableFloater());
// CF-PORT-NEXT(UI):             for (auto floater : floaterlist)
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 floater->closeFloater();
// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):         if (gMenuHolder) gMenuHolder->hideMenus();
// CF-PORT-NEXT(UI):         return true;
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };
// CF-PORT-NEXT(UI): // </FS:Ansariel>

// CF-PORT-NEXT(UI): class LLFileEnableCloseAllWindows : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         LLFloaterSnapshot* floater_snapshot = LLFloaterSnapshot::findInstance();
// CF-PORT-NEXT(UI):         bool is_floaters_snapshot_opened = (floater_snapshot && floater_snapshot->isInVisibleChain());
// CF-PORT-NEXT(UI):         bool open_children = gFloaterView->allChildrenClosed() && !is_floaters_snapshot_opened;
// CF-PORT-NEXT(UI):         return !open_children && !LLNotificationsUI::LLToast::isAlertToastShown();
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };

// CF-PORT-NEXT(UI): class LLFileCloseAllWindows : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         bool app_quitting = false;
// CF-PORT-NEXT(UI):         gFloaterView->closeAllChildren(app_quitting);
// CF-PORT-NEXT(UI):         LLFloaterSnapshot* floater_snapshot = LLFloaterSnapshot::findInstance();
// CF-PORT-NEXT(UI):         if (floater_snapshot)
// CF-PORT-NEXT(UI):             floater_snapshot->closeFloater(app_quitting);
// CF-PORT-NEXT(UI):         if (gMenuHolder) gMenuHolder->hideMenus();
// CF-PORT-NEXT(UI):         return true;
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };

// CF-PORT-NEXT(UI): class LLFileTakeSnapshotToDisk : public view_listener_t
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     bool handleEvent(const LLSD& userdata)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         LLPointer<LLImageRaw> raw = new LLImageRaw;

// CF-PORT-NEXT(UI):         S32 width = gViewerWindow->getWindowWidthRaw();
// CF-PORT-NEXT(UI):         S32 height = gViewerWindow->getWindowHeightRaw();

// CF-PORT-NEXT(UI):         bool render_ui = gSavedSettings.getBOOL("RenderUIInSnapshot");
// CF-PORT-NEXT(UI):         bool render_hud = gSavedSettings.getBOOL("RenderHUDInSnapshot");
// CF-PORT-NEXT(UI):         bool render_no_post = gSavedSettings.getBOOL("RenderSnapshotNoPost");
// CF-PORT-NEXT(UI):         bool render_balance = gSavedSettings.getBOOL("RenderBalanceInSnapshot");

// CF-PORT-NEXT(UI):         bool high_res = gSavedSettings.getBOOL("HighResSnapshot");
// CF-PORT-NEXT(UI):         if (high_res)
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             width *= 2;
// CF-PORT-NEXT(UI):             height *= 2;
// CF-PORT-NEXT(UI):             // not compatible with UI/HUD
// CF-PORT-NEXT(UI):             render_ui = false;
// CF-PORT-NEXT(UI):             render_hud = false;
// CF-PORT-NEXT(UI):         }

// CF-PORT-NEXT(UI):         if (gViewerWindow->rawSnapshot(raw,
// CF-PORT-NEXT(UI):                                        width,
// CF-PORT-NEXT(UI):                                        height,
// CF-PORT-NEXT(UI):                                        true,
// CF-PORT-NEXT(UI):                                        false,
// CF-PORT-NEXT(UI):                                        render_ui,
// CF-PORT-NEXT(UI):                                        render_hud,
// CF-PORT-NEXT(UI):                                        false,
// CF-PORT-NEXT(UI):                                        render_no_post,
// CF-PORT-NEXT(UI):                                        render_balance,
// CF-PORT-NEXT(UI):                                        LLSnapshotModel::SNAPSHOT_TYPE_COLOR,
// CF-PORT-NEXT(UI):                                        high_res ? S32_MAX : MAX_SNAPSHOT_IMAGE_SIZE)) //per side
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             LLPointer<LLImageFormatted> formatted;
// CF-PORT-NEXT(UI):             LLSnapshotModel::ESnapshotFormat fmt = (LLSnapshotModel::ESnapshotFormat) gSavedSettings.getS32("SnapshotFormat");
// CF-PORT-NEXT(UI):             switch (fmt)
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):             case LLSnapshotModel::SNAPSHOT_FORMAT_JPEG:
// CF-PORT-NEXT(UI):                 formatted = new LLImageJPEG(gSavedSettings.getS32("SnapshotQuality"));
// CF-PORT-NEXT(UI):                 break;
// CF-PORT-NEXT(UI):             default:
// CF-PORT-NEXT(UI):                 LL_WARNS() << "Unknown local snapshot format: " << fmt << LL_ENDL;
// CF-PORT-NEXT(UI):             case LLSnapshotModel::SNAPSHOT_FORMAT_PNG:
// CF-PORT-NEXT(UI):                 formatted = new LLImagePNG;
// CF-PORT-NEXT(UI):                 break;
// CF-PORT-NEXT(UI):             case LLSnapshotModel::SNAPSHOT_FORMAT_BMP:
// CF-PORT-NEXT(UI):                 formatted = new LLImageBMP;
// CF-PORT-NEXT(UI):                 break;
// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):             formatted->enableOverSize() ;
// CF-PORT-NEXT(UI):             formatted->encode(raw, 0);
// CF-PORT-NEXT(UI):             formatted->disableOverSize() ;
// CF-PORT-NEXT(UI):             LLSnapshotLivePreview::saveLocal(formatted);
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):         return true;
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): };

class LLFileQuit : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        LLAppViewer::instance()->userQuit();
        return true;
    }
};


// CF-PORT-NEXT(UI): void handle_compress_image()
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     LLFilePicker& picker = LLFilePicker::instance();
// CF-PORT-NEXT(UI):     if (picker.getMultipleOpenFiles(LLFilePicker::FFLOAD_IMAGE))
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         std::string infile = picker.getFirstFile();
// CF-PORT-NEXT(UI):         while (!infile.empty())
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             std::string outfile = infile + ".j2c";

// CF-PORT-NEXT(UI):             LL_INFOS() << "Input:  " << infile << LL_ENDL;
// CF-PORT-NEXT(UI):             LL_INFOS() << "Output: " << outfile << LL_ENDL;

// CF-PORT-NEXT(UI):             bool success;

// CF-PORT-NEXT(UI):             success = LLViewerTextureList::createUploadFile(infile, outfile, IMG_CODEC_TGA);

// CF-PORT-NEXT(UI):             if (success)
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 LL_INFOS() << "Compression complete" << LL_ENDL;
// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):             else
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 LL_INFOS() << "Compression failed: " << LLImage::getLastThreadError() << LL_ENDL;
// CF-PORT-NEXT(UI):             }

// CF-PORT-NEXT(UI):             infile = picker.getNextFile();
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): }

// CF-PORT-NEXT(UI): // No convinient check in LLFile, and correct way would be something
// CF-PORT-NEXT(UI): // like GetFileSizeEx, which is too OS specific for current purpose
// CF-PORT-NEXT(UI): // so doing dirty, but OS independent fopen and fseek
// CF-PORT-NEXT(UI): size_t get_file_size(std::string &filename)
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     LLFILE* file = LLFile::fopen(filename, LLFILE_MODE("rb"));       /*Flawfinder: ignore*/
// CF-PORT-NEXT(UI):     if (!file)
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         LL_WARNS() << "Error opening " << filename << LL_ENDL;
// CF-PORT-NEXT(UI):         return 0;
// CF-PORT-NEXT(UI):     }

// CF-PORT-NEXT(UI):     // read in the whole file
// CF-PORT-NEXT(UI):     fseek(file, 0L, SEEK_END);
// CF-PORT-NEXT(UI):     size_t file_length = (size_t)ftell(file);
// CF-PORT-NEXT(UI):     fclose(file);
// CF-PORT-NEXT(UI):     return file_length;
// CF-PORT-NEXT(UI): }

// CF-PORT-NEXT(UI): void handle_compress_file_test()
// CF-PORT-NEXT(UI): {
// CF-PORT-NEXT(UI):     LLFilePicker& picker = LLFilePicker::instance();
// CF-PORT-NEXT(UI):     if (picker.getOpenFile())
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         std::string infile = picker.getFirstFile();
// CF-PORT-NEXT(UI):         if (!infile.empty())
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             std::string packfile = infile + ".pack_test";
// CF-PORT-NEXT(UI):             std::string unpackfile = infile + ".unpack_test";

// CF-PORT-NEXT(UI):             S64Bytes initial_size = S64Bytes(get_file_size(infile));

// CF-PORT-NEXT(UI):             bool success;

// CF-PORT-NEXT(UI):             F64 total_seconds = LLTimer::getTotalSeconds();
// CF-PORT-NEXT(UI):             success = gzip_file(infile, packfile);
// CF-PORT-NEXT(UI):             F64 result_pack_seconds = LLTimer::getTotalSeconds() - total_seconds;

// CF-PORT-NEXT(UI):             if (success)
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 S64Bytes packed_size = S64Bytes(get_file_size(packfile));

// CF-PORT-NEXT(UI):                 LL_INFOS() << "Packing complete, time: " << result_pack_seconds << " size: " << packed_size << LL_ENDL;
// CF-PORT-NEXT(UI):                 total_seconds = LLTimer::getTotalSeconds();
// CF-PORT-NEXT(UI):                 success = gunzip_file(packfile, unpackfile);
// CF-PORT-NEXT(UI):                 F64 result_unpack_seconds = LLTimer::getTotalSeconds() - total_seconds;

// CF-PORT-NEXT(UI):                 if (success)
// CF-PORT-NEXT(UI):                 {
// CF-PORT-NEXT(UI):                     S64Bytes unpacked_size = S64Bytes(get_file_size(unpackfile));

// CF-PORT-NEXT(UI):                     LL_INFOS() << "Unpacking complete, time: " << result_unpack_seconds << " size: " << unpacked_size << LL_ENDL;

// CF-PORT-NEXT(UI):                     LLSD args;
// CF-PORT-NEXT(UI):                     args["FILE"] = infile;
// CF-PORT-NEXT(UI):                     args["PACK_TIME"] = result_pack_seconds;
// CF-PORT-NEXT(UI):                     args["UNPACK_TIME"] = result_unpack_seconds;
// CF-PORT-NEXT(UI):                     args["SIZE"] = LLSD::Integer(initial_size.valueInUnits<LLUnits::Kilobytes>());
// CF-PORT-NEXT(UI):                     args["PSIZE"] = LLSD::Integer(packed_size.valueInUnits<LLUnits::Kilobytes>());
// CF-PORT-NEXT(UI):                     args["USIZE"] = LLSD::Integer(unpacked_size.valueInUnits<LLUnits::Kilobytes>());
// CF-PORT-NEXT(UI):                     LLNotificationsUtil::add("CompressionTestResults", args);

// CF-PORT-NEXT(UI):                     LLFile::remove(packfile);
// CF-PORT-NEXT(UI):                     LLFile::remove(unpackfile);
// CF-PORT-NEXT(UI):                 }
// CF-PORT-NEXT(UI):                 else
// CF-PORT-NEXT(UI):                 {
// CF-PORT-NEXT(UI):                     LL_INFOS() << "Failed to uncompress file: " << packfile << LL_ENDL;
// CF-PORT-NEXT(UI):                     LLFile::remove(packfile);
// CF-PORT-NEXT(UI):                 }

// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):             else
// CF-PORT-NEXT(UI):             {
// CF-PORT-NEXT(UI):                 LL_INFOS() << "Failed to compres file: " << infile << LL_ENDL;
// CF-PORT-NEXT(UI):             }
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):         else
// CF-PORT-NEXT(UI):         {
// CF-PORT-NEXT(UI):             LL_INFOS() << "Failed to open file" << LL_ENDL;
// CF-PORT-NEXT(UI):         }
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI):     else
// CF-PORT-NEXT(UI):     {
// CF-PORT-NEXT(UI):         LL_INFOS() << "Failed to open file" << LL_ENDL;
// CF-PORT-NEXT(UI):     }
// CF-PORT-NEXT(UI): }


LLUUID upload_new_resource(
    const std::string& src_filename,
    std::string name,
    std::string desc,
    S32 compression_info,
    LLFolderType::EType destination_folder_type,
    LLInventoryType::EType inv_type,
    U32 next_owner_perms,
    U32 group_perms,
    U32 everyone_perms,
    const std::string& display_name,
    LLAssetStorage::LLStoreAssetCallback callback,
    S32 expected_upload_cost,
    void *userdata,
    bool show_inventory)
{

    LLResourceUploadInfo::ptr_t uploadInfo(std::make_shared<LLNewFileResourceUploadInfo>(
        src_filename,
        name, desc, compression_info,
        destination_folder_type, inv_type,
        next_owner_perms, group_perms, everyone_perms,
        expected_upload_cost, LLUUID::null, show_inventory));
    upload_new_resource(uploadInfo, callback, userdata);

    return LLUUID::null;
}

void upload_done_callback(
    const LLUUID& uuid,
    void* user_data,
    S32 result,
    LLExtStat ext_status) // StoreAssetData callback (fixed)
{
    LLResourceData* data = (LLResourceData*)user_data;
    S32 expected_upload_cost = data ? data->mExpectedUploadCost : 0;
    //LLAssetType::EType pref_loc = data->mPreferredLocation;
    bool is_balance_sufficient = true;

    if(data)
    {
        if (result >= 0)
        {
            LLFolderType::EType dest_loc = (data->mPreferredLocation == LLFolderType::FT_NONE) ? LLFolderType::assetTypeToFolderType(data->mAssetInfo.mType) : data->mPreferredLocation;

            if (LLAssetType::AT_SOUND == data->mAssetInfo.mType ||
                LLAssetType::AT_TEXTURE == data->mAssetInfo.mType ||
                LLAssetType::AT_ANIMATION == data->mAssetInfo.mType)
            {
                // Charge the user for the upload.
                LLViewerRegion* region = gAgent.getRegion();

                if(!(can_afford_transaction(expected_upload_cost)))
                {
                    // CF-PORT-NEXT(BUY-CURRENCY): LLBuyCurrencyHTML::openCurrencyFloater( "", expected_upload_cost );
                    is_balance_sufficient = false;
                }
                else if(region)
                {
                    // Charge user for upload
                    gStatusBar->debitBalance(expected_upload_cost);

                    LLMessageSystem* msg = gMessageSystem;
                    msg->newMessageFast(_PREHASH_MoneyTransferRequest);
                    msg->nextBlockFast(_PREHASH_AgentData);
                    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
                    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
                    msg->nextBlockFast(_PREHASH_MoneyData);
                    msg->addUUIDFast(_PREHASH_SourceID, gAgent.getID());
                    msg->addUUIDFast(_PREHASH_DestID, LLUUID::null);
                    msg->addU8("Flags", 0);
                    // we tell the sim how much we were expecting to pay so it
                    // can respond to any discrepancy
                    msg->addS32Fast(_PREHASH_Amount, expected_upload_cost);
                    msg->addU8Fast(_PREHASH_AggregatePermNextOwner, (U8)LLAggregatePermissions::AP_EMPTY);
                    msg->addU8Fast(_PREHASH_AggregatePermInventory, (U8)LLAggregatePermissions::AP_EMPTY);
                    msg->addS32Fast(_PREHASH_TransactionType, TRANS_UPLOAD_CHARGE);
                    msg->addStringFast(_PREHASH_Description, NULL);
                    msg->sendReliable(region->getHost());
                }
            }

            if(is_balance_sufficient)
            {
                // Actually add the upload to inventory
                LL_INFOS() << "Adding " << uuid << " to inventory." << LL_ENDL;
                const LLUUID folder_id = gInventory.findCategoryUUIDForType(dest_loc);
                if(folder_id.notNull())
                {
                    U32 next_owner_perms = data->mNextOwnerPerm;
                    if(PERM_NONE == next_owner_perms)
                    {
                        next_owner_perms = PERM_MOVE | PERM_TRANSFER;
                    }
                    create_inventory_item(gAgent.getID(), gAgent.getSessionID(),
                                  folder_id, data->mAssetInfo.mTransactionID, data->mAssetInfo.getName(),
                                  data->mAssetInfo.getDescription(), data->mAssetInfo.mType,
                                  data->mInventoryType, NO_INV_SUBTYPE, next_owner_perms,
                                  LLPointer<LLInventoryCallback>(NULL));
                }
                else
                {
                    LL_WARNS() << "Can't find a folder to put it in" << LL_ENDL;
                }
            }
        }
        else //     if(result >= 0)
        {
            LLSD args;
            args["FILE"] = LLInventoryType::lookupHumanReadable(data->mInventoryType);
            args["REASON"] = std::string(LLAssetStorage::getErrorString(result));
            LLNotificationsUtil::add("CannotUploadReason", args);
        }

        delete data;
        data = NULL;
    }

    LLUploadDialog::modalUploadFinished();

    // *NOTE: This is a pretty big hack. What this does is check the
    // file picker if there are any more pending uploads. If so,
    // upload that file.
    // libcrystalfrost: the renderer's picker keeps no list of files: the bulk upload (do_bulk_upload) uploads them all
    const std::string next_file; // CF-CUT(UI): = LLFilePicker::instance().getNextFile();
    if(is_balance_sufficient && !next_file.empty())
    {
        std::string asset_name = gDirUtilp->getBaseFileName(next_file, true);
        LLStringUtil::replaceNonstandardASCII( asset_name, '?' );
        LLStringUtil::replaceChar(asset_name, '|', '?');
        LLStringUtil::stripNonprintable(asset_name);
        LLStringUtil::trim(asset_name);

        std::string display_name = LLStringUtil::null;
        LLAssetStorage::LLStoreAssetCallback callback;
        void *userdata = NULL;
        upload_new_resource(
            next_file,
            asset_name,
            asset_name, // file
            0,
            LLFolderType::FT_NONE,
            LLInventoryType::IT_NONE,
            LLFloaterPerms::getNextOwnerPerms("Uploads"),
            LLFloaterPerms::getGroupPerms("Uploads"),
            LLFloaterPerms::getEveryonePerms("Uploads"),
            display_name,
            callback,
            expected_upload_cost, // assuming next in a group of uploads is of roughly the same type, i.e. same upload cost
            userdata);
    }
}

void upload_new_resource(
    LLResourceUploadInfo::ptr_t &uploadInfo,
    LLAssetStorage::LLStoreAssetCallback callback,
    void *userdata)
{
    if(gDisconnected)
    {
        return ;
    }

//     uploadInfo->setAssetType(assetType);
//     uploadInfo->setTransactionId(tid);


    std::string url = gAgent.getRegionCapability("NewFileAgentInventory");

    if ( !url.empty() )
    {
        LLViewerAssetUpload::EnqueueInventoryUpload(url, uploadInfo);
    }
    else
    {
        uploadInfo->prepareUpload();
        uploadInfo->logPreparedUpload();

        LL_INFOS() << "NewAgentInventory capability not found, new agent inventory via asset system." << LL_ENDL;
        // check for adequate funds
        // TODO: do this check on the sim
        if (LLAssetType::AT_SOUND == uploadInfo->getAssetType() ||
            LLAssetType::AT_TEXTURE == uploadInfo->getAssetType() ||
            LLAssetType::AT_ANIMATION == uploadInfo->getAssetType())
        {
            S32 balance = gStatusBar->getBalance();
            if (balance < uploadInfo->getExpectedUploadCost())
            {
                // insufficient funds, bail on this upload
                // CF-PORT-NEXT(BUY-CURRENCY): LLBuyCurrencyHTML::openCurrencyFloater("", uploadInfo->getExpectedUploadCost());
                return;
            }
        }

        LLResourceData* data = new LLResourceData;
        data->mAssetInfo.mTransactionID = uploadInfo->getTransactionId();
        data->mAssetInfo.mUuid = uploadInfo->getAssetId();
        data->mAssetInfo.mType = uploadInfo->getAssetType();
        data->mAssetInfo.mCreatorID = gAgentID;
        data->mInventoryType = uploadInfo->getInventoryType();
        data->mNextOwnerPerm = uploadInfo->getNextOwnerPerms();
        data->mExpectedUploadCost = uploadInfo->getExpectedUploadCost();
        data->mUserData = userdata;
        data->mAssetInfo.setName(uploadInfo->getName());
        data->mAssetInfo.setDescription(uploadInfo->getDescription());
        data->mPreferredLocation = uploadInfo->getDestinationFolderType();

        LLAssetStorage::LLStoreAssetCallback asset_callback = &upload_done_callback;
        if (callback)
        {
            asset_callback = callback;
        }
        gAssetStorage->storeAssetData(
            data->mAssetInfo.mTransactionID,
            data->mAssetInfo.mType,
            asset_callback,
            (void*)data,
            false);
    }
}

// <FS:Ansariel> FIRE-30632: Bulk Windlight import
static std::set<std::string> windlight_filenames;
static bool bulk_windlight_import_active = false;

void on_windlight_imported(LLUUID inventory_id, LLSD results, const std::string& name)
{
    if (inventory_id.isNull() || !results["success"].asBoolean())
    {
        LLSD args;
        args["NAME"] = name;
        LLNotificationsUtil::add("CantCreateInventoryName", args);
    }

    windlight_filenames.erase(name);

    if (windlight_filenames.empty())
    {
        bulk_windlight_import_active = false;
        LLUploadDialog::modalUploadFinished();
        LLNotificationsUtil::add("WindlightBulkImportFinished");
    }
}

const void import_windlight_bulk(const std::vector<std::string>& filenames, LLFilePicker::ELoadFilter filter_type, LLSettingsType::type_e settings_type)
{
    LLSD messages;
    LLSettingsBase::ptr_t settings;
    if (filenames.size() < 1) return;

    bulk_windlight_import_active = true;
    LLUploadDialog::modalUploadDialog(LLTrans::getString("ImportingWindlightBulk"));

    const LLUUID parent_id = gInventory.findCategoryUUIDForType(LLFolderType::FT_SETTINGS);

    windlight_filenames.clear();
    windlight_filenames.insert(filenames.begin(), filenames.end());

    for (auto& filename : filenames)
    {
        switch (settings_type)
        {
            case LLSettingsType::ST_SKY:
                settings = LLEnvironment::createSkyFromLegacyPreset(filename, messages);
                break;
            case LLSettingsType::ST_WATER:
                settings = LLEnvironment::createWaterFromLegacyPreset(filename, messages);
                break;
            case LLSettingsType::ST_DAYCYCLE:
                settings = LLEnvironment::createDayCycleFromLegacyPreset(filename, messages);
                break;
            default:
                settings.reset();
                break;
        }

        if (settings)
        {
            LLSettingsVOBase::createInventoryItem(settings, parent_id, LLURI::unescape(gDirUtilp->getBaseFileName(filename, true)),
                [filename](LLUUID asset_id, LLUUID inventory_id, LLUUID, LLSD results) { on_windlight_imported(inventory_id, results, filename); });
        }
        else
        {
            LLNotificationsUtil::add("WLImportFail", messages);
            windlight_filenames.erase(filename);
        }
    }

    // For error cases
    if (windlight_filenames.empty())
    {
        bulk_windlight_import_active = false;
        LLUploadDialog::modalUploadFinished();
        LLNotificationsUtil::add("WindlightBulkImportFinished");
    }
}

class FSFileImportWindlightBulk : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        LLSettingsType::type_e settings_type = (LLSettingsType::type_e)userdata.asInteger();
        LLFilePickerReplyThread::startPicker(boost::bind(&import_windlight_bulk, _1, _2, settings_type), LLFilePicker::FFLOAD_XML, true);
        return true;
    }
};

class FSFileEnableImportWindlightBulk : public view_listener_t
{
    bool handleEvent(const LLSD& userdata)
    {
        return !bulk_windlight_import_active;
    }
};
// </FS:Ansariel>

void init_menu_file()
{
    view_listener_t::addCommit(new LLFileUploadImage(), "File.UploadImage");
    view_listener_t::addCommit(new LLFileUploadSound(), "File.UploadSound");
    view_listener_t::addCommit(new LLFileUploadAnim(), "File.UploadAnim");
    view_listener_t::addCommit(new LLFileUploadModel(), "File.UploadModel");
    view_listener_t::addCommit(new LLFileUploadMaterial(), "File.UploadMaterial");
    view_listener_t::addCommit(new LLFileUploadBulk(), "File.UploadBulk");
    // CF-PORT-NEXT(UI): view_listener_t::addCommit(new LLFileCloseWindow(), "File.CloseWindow");
    // CF-PORT-NEXT(UI): view_listener_t::addCommit(new LLFileCloseAllWindows(), "File.CloseAllWindows");
    // CF-PORT-NEXT(UI): view_listener_t::addEnable(new LLFileEnableCloseWindow(), "File.EnableCloseWindow");
    // CF-PORT-NEXT(UI): view_listener_t::addEnable(new LLFileEnableCloseAllWindows(), "File.EnableCloseAllWindows");
    // CF-PORT-NEXT(UI): view_listener_t::addCommit(new LLFileTakeSnapshotToDisk(), "File.TakeSnapshotToDisk");
    view_listener_t::addCommit(new LLFileQuit(), "File.Quit");

    view_listener_t::addEnable(new LLFileEnableUpload(), "File.EnableUpload");
    view_listener_t::addEnable(new LLFileEnableUploadModel(), "File.EnableUploadModel");
    view_listener_t::addEnable(new LLFileEnableUploadMaterial(), "File.EnableUploadMaterial");
    view_listener_t::addMenu(new LLMeshEnabled(), "File.MeshEnabled");
    view_listener_t::addMenu(new LLMeshUploadVisible(), "File.VisibleUploadModel");
    view_listener_t::addCommit(new FSFileImportLinkset(), "File.ImportLinkset");    // <FS:CR> Import linkset item

    // <FS:Ansariel> FIRE-30632: Bulk Windlight import
    view_listener_t::addCommit(new FSFileImportWindlightBulk(), "File.ImportWindlightBulk");
    view_listener_t::addEnable(new FSFileEnableImportWindlightBulk(), "File.EnableImportWindlightBulk");
    // </FS:Ansariel>

    // <FS:Ansariel> FIRE-24125: Add option to close all floaters of a group
    // CF-PORT-NEXT(UI): view_listener_t::addCommit(new FSFileCloseWindowGroup(), "File.CloseWindowGroup");
    // CF-PORT-NEXT(UI): view_listener_t::addEnable(new FSFileEnableCloseWindowGroup(), "File.EnableCloseWindowGroup");
    // </FS:Ansariel>

    // "File.SaveTexture" moved to llpanelmaininventory so that it can be properly handled.
}
