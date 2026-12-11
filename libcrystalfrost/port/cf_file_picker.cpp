/*
 * libcrystalfrost - the OS file picker, opened by the renderer: the channel "file_picker" (port/cf_file_picker.h).
 *
 * The filters' labels and file types are llfilepicker.cpp's (its Windows filter strings).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_file_picker.h"

#include "cf_ui_model.h"

#include <map>
#include <utility>

namespace cf
{
namespace file_picker
{
namespace
{
    const char* CHANNEL = "file_picker";

    struct Request
    {
        done_t done;
        std::function<void()> cancelled;
    };
    std::map<S32, Request> sRequests;
    S32 sNext = 1;

    // llfilepicker.cpp: IMAGE_FILTER, SOUND_FILTER... (label, types)
    std::pair<std::string, std::string> loadFilter(LLFilePicker::ELoadFilter filter)
    {
        switch (filter)
        {
            case LLFilePicker::FFLOAD_WAV:              return { "Sounds", "wav" };
            case LLFilePicker::FFLOAD_IMAGE:            return { "Images", "tga bmp jpg jpeg png" };
            case LLFilePicker::FFLOAD_ANIM:             return { "Animations", "bvh anim" };
            case LLFilePicker::FFLOAD_XML:              return { "XML files", "xml" };
            case LLFilePicker::FFLOAD_SLOBJECT:         return { "Objects", "slobject" };
            case LLFilePicker::FFLOAD_RAW:              return { "RAW files", "raw" };
            case LLFilePicker::FFLOAD_MODEL:            return { "Model files", "dae gltf glb" };
            case LLFilePicker::FFLOAD_COLLADA:          return { "Scene", "dae" };
            case LLFilePicker::FFLOAD_SCRIPT:           return { "Script files", "lsl lua luau" };
            case LLFilePicker::FFLOAD_DICTIONARY:       return { "Dictionary files", "dic xcu" };
            case LLFilePicker::FFLOAD_EXE:              return { "Programs", "exe" };
            case LLFilePicker::FFLOAD_MATERIAL:         return { "GLTF Files", "gltf glb" };
            case LLFilePicker::FFLOAD_MATERIAL_TEXTURE: return { "GLTF Import", "gltf glb tga bmp jpg jpeg png" };
            case LLFilePicker::FFLOAD_HDRI:             return { "HDRI Files", "exr" };
            case LLFilePicker::FFLOAD_GLTF:             return { "glTF", "gltf glb" };
            case LLFilePicker::FFLOAD_IMPORT:           return { "Import", "oxp" };
            default:                                    return { "All Files", "" };
        }
    }

    std::pair<std::string, std::string> saveFilter(LLFilePicker::ESaveFilter filter)
    {
        switch (filter)
        {
            case LLFilePicker::FFSAVE_WAV:      return { "WAV Sounds", "wav" };
            case LLFilePicker::FFSAVE_TGA:      return { "Targa Images", "tga" };
            case LLFilePicker::FFSAVE_BMP:      return { "Bitmap Images", "bmp" };
            case LLFilePicker::FFSAVE_PNG:      return { "PNG Images", "png" };
            case LLFilePicker::FFSAVE_TGAPNG:   return { "PNG or Targa Images", "png tga" };
            case LLFilePicker::FFSAVE_JPEG:     return { "JPEG Images", "jpg jpeg" };
            case LLFilePicker::FFSAVE_AVI:      return { "AVI Movie File", "avi" };
            case LLFilePicker::FFSAVE_ANIM:     return { "XAF Anim File", "xaf" };
            case LLFilePicker::FFSAVE_GLTF:     return { "glTF Asset File", "gltf" };
            case LLFilePicker::FFSAVE_XML:      return { "XML File", "xml" };
            case LLFilePicker::FFSAVE_COLLADA:  return { "COLLADA File", "dae" };
            case LLFilePicker::FFSAVE_RAW:      return { "RAW files", "raw" };
            case LLFilePicker::FFSAVE_J2C:      return { "Compressed Images", "j2c" };
            case LLFilePicker::FFSAVE_SCRIPT:   return { "Script files", "lsl lua luau" };
            case LLFilePicker::FFSAVE_BEAM:     return { "Selection Beams", "xml" };
            case LLFilePicker::FFSAVE_EXPORT:   return { "OXP Backup Files", "oxp" };
            case LLFilePicker::FFSAVE_CSV:      return { "Comma Seperated Values", "csv" };
            default:                            return { "All Files", "" };
        }
    }

    void ask(bool is_save, S32 filter, bool multiple, const std::pair<std::string, std::string>& f,
             const std::string& proposed, done_t done, std::function<void()> cancelled)
    {
        const S32 id = sNext++;
        sRequests[id] = { std::move(done), std::move(cancelled) };
        LLSD m = LLSD::emptyMap();
        m["kind"] = "open";
        m["id"] = id;
        m["save"] = is_save;
        m["multiple"] = multiple;
        m["filter"] = filter;
        m["label"] = f.first;
        m["extensions"] = f.second;
        m["proposed_name"] = proposed;
        cf::uimodel::publish(CHANNEL, m);
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        auto it = sRequests.find(in["id"].asInteger());
        if (it == sRequests.end())
        {
            return;
        }
        Request request = std::move(it->second);
        sRequests.erase(it);
        if (action == "picked")
        {
            std::vector<std::string> files;
            for (const LLSD& f : llsd::inArray(in["files"]))
            {
                if (!f.asString().empty())
                {
                    files.push_back(f.asString());
                }
            }
            if (!files.empty())
            {
                if (request.done)
                {
                    request.done(files);
                }
                return;
            }
        }
        if (request.cancelled)
        {
            request.cancelled();
        }
    }
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    cf::uimodel::registerHandler(CHANNEL, &onAction);
}

void open(LLFilePicker::ELoadFilter filter, bool multiple, done_t done, std::function<void()> cancelled)
{
    ask(false, (S32)filter, multiple, loadFilter(filter), std::string(), std::move(done), std::move(cancelled));
}

void save(LLFilePicker::ESaveFilter filter, const std::string& proposed_name, done_t done, std::function<void()> cancelled)
{
    ask(true, (S32)filter, false, saveFilter(filter), proposed_name, std::move(done), std::move(cancelled));
}
}
}
