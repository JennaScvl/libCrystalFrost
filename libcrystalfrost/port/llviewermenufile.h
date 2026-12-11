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
 * @file llviewermenufile.h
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

#ifndef LLVIEWERMENUFILE_H
#define LLVIEWERMENUFILE_H

#include "llfoldertype.h"
#include "llassetstorage.h"
#include "llinventorytype.h"
#include "llfilepicker.h"
#include <queue>

#include "llviewerassetupload.h"
#include <boost/signals2.hpp> // <FS:CR Threaded Filepickers />

class LLTransactionID;
class LLPluginClassMedia;


void init_menu_file();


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
    bool show_inventory = true);

void upload_new_resource(
    LLResourceUploadInfo::ptr_t &uploadInfo,
    LLAssetStorage::LLStoreAssetCallback callback = LLAssetStorage::LLStoreAssetCallback(),
    void *userdata = NULL);

bool get_bulk_upload_expected_cost(
    const std::vector<std::string>& filenames,
    bool allow_2k,
    S32& total_cost,
    S32& file_count,
    S32& bvh_count,
    S32& textures_2k_count);

void do_bulk_upload(std::vector<std::string> filenames, bool allow_2k, const LLUUID &dest_folder);

void upload_single_file(
    const std::vector<std::string>& filenames,
    LLFilePicker::ELoadFilter type,
    const LLUUID& dest);

void upload_bulk(
    const std::vector<std::string>& filenames,
    LLFilePicker::ELoadFilter type,
    bool allow_2k,
    const LLUUID& dest);

// libcrystalfrost: the file pickers. Firestorm's LLFilePickerThread (an LLThread running LLFilePicker) and
// LLMediaFilePicker (the media plugins' picker, CF-PORT-NEXT(MEDIA)) are replaced by the renderer's picker
// (port/cf_file_picker.h); LLFilePickerReplyThread keeps Firestorm's interface.
class LLFilePickerReplyThread
{
public:

    typedef boost::signals2::signal<void(const std::vector<std::string>& filenames, LLFilePicker::ELoadFilter load_filter, LLFilePicker::ESaveFilter save_filter)> file_picked_signal_t;

    static void startPicker(const file_picked_signal_t::slot_type& cb, LLFilePicker::ELoadFilter filter, bool get_multiple, const file_picked_signal_t::slot_type& failure_cb = file_picked_signal_t());
    static void startPicker(const file_picked_signal_t::slot_type& cb, LLFilePicker::ESaveFilter filter, const std::string &proposed_name, const file_picked_signal_t::slot_type& failure_cb = file_picked_signal_t());
};

#endif
