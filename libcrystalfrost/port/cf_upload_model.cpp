/*
 * libcrystalfrost - the upload floaters' model: the channel "upload" (port/cf_upload_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_upload_model.h"

#include "../client/cf_appearance.h"
#include "../client/cf_skeleton.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llbutton.h"
#include "llfloater.h"
#include "llfloaterbvhpreview.h"
#include "llfloaterimagepreview.h"
#include "llfloaterreg.h"
#include "llsdserialize.h"
#include "llviewercamera.h"
#include "llvoavatar.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cf
{
namespace upload
{
namespace
{
    const char* CHANNEL = "upload";
    const std::pair<const char*, const char*> INSTANCES[] = {
        { "upload_image", "floater_image_preview.xml" },
        { "upload_anim_bvh", "floater_animation_bvh_preview.xml" },
        { "upload_anim_anim", "floater_animation_anim_preview.xml" },
        { "upload_sound", "floater_sound_preview.xml" },
        { "upload_script", "floater_script_preview.xml" },
    };
    const char* PREVIEW_COMBO = "clothing_type_combo";

    bool sOwns = false;

    struct Window
    {
        LLHandle<LLFloater> floater;
        std::string file;
        bool live = false;
        cf::mirror::ViewMirror mirror;
        bool published = false;
        std::string title;
        std::vector<LLSD> pending;
        std::map<std::string, std::string> last;
    };
    std::map<std::string, std::unique_ptr<Window>> sWindows;

    S32 sNextId = 1;

    const char* fileOf(const std::string& instance)
    {
        for (const auto& [name, file] : INSTANCES)
        {
            if (instance == name)
            {
                return file;
            }
        }
        return nullptr;
    }

    void publishKind(const char* kind, const std::string& id)
    {
        LLSD m = LLSD::emptyMap();
        m["kind"] = kind;
        m["id"] = id;
        cf::uimodel::publish(CHANNEL, m);
    }

    LLSD previewOf(LLFloater* floater)
    {
        if (LLFloaterImagePreview* image = dynamic_cast<LLFloaterImagePreview*>(floater))
        {
            return image->fsPreview();
        }
        if (LLFloaterBvhPreview* bvh = dynamic_cast<LLFloaterBvhPreview*>(floater))
        {
            return bvh->fsPreview();
        }
        return LLSD();
    }

    void flushWindow(const std::string& id, Window& w)
    {
        LLFloater* floater = w.floater.get();
        LLSD message = LLSD::emptyMap();
        bool any = false;
        const std::string title = floater->getCurrentTitle();
        if (!w.published || title != w.title)
        {
            w.title = title;
            message["title"] = title;
            any = true;
        }
        LLSD widgets = w.mirror.changedWidgets();
        if (widgets.size() > 0)
        {
            message["widgets"] = widgets;
            any = true;
        }
        LLSD preview = previewOf(floater);
        if (preview.isMap())
        {
            for (const char* part : { "preview", "image", "pose", "mesh" })
            {
                if (!preview.has(part))
                {
                    continue;
                }
                const std::string notation = preview[part].has("version")
                    ? preview[part]["version"].asString()
                    : ll_pretty_print_sd(preview[part]);
                std::string& last = w.last[part];
                if (notation != last)
                {
                    last = notation;
                    message[part] = preview[part];
                    any = true;
                }
            }
        }
        if (any)
        {
            message["kind"] = "state";
            message["id"] = id;
            cf::uimodel::publish(CHANNEL, message);
        }
        w.published = true;
    }

    void flush()
    {
        for (auto it = sWindows.begin(); it != sWindows.end();)
        {
            if (!it->second->floater.get())
            {
                publishKind("close", it->first);
                it = sWindows.erase(it);
                continue;
            }
            if (sOwns)
            {
                flushWindow(it->first, *it->second);
            }
            ++it;
        }
    }

    Window* windowOf(const LLSD& in)
    {
        auto it = sWindows.find(in["id"].asString());
        return it != sWindows.end() && it->second->floater.get() ? it->second.get() : nullptr;
    }

    void apply(Window& w, const LLSD& in)
    {
        if (!w.mirror.handleAction(in))
        {
            LL_WARNS("UIModel") << CHANNEL << ": unknown action " << in["action"].asString() << LL_ENDL;
        }
    }

    void upload(const std::string& id, Window& w)
    {
        LLFloater* floater = w.floater.get();
        for (const LLSD& input : w.pending)
        {
            apply(w, input);
        }
        w.pending.clear();
        LLButton* ok = floater->findChild<LLButton>("ok_btn");
        if (ok && ok->getEnabled())
        {
            ok->onCommit();
        }
        else
        {
            LL_WARNS("UIModel") << CHANNEL << ": the Upload button is " << (ok ? "disabled" : "missing") << LL_ENDL;
        }
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            for (auto& [id, w] : sWindows)
            {
                w->published = false;
                w->mirror.invalidate();
                w->last.clear();
            }
            return;
        }
        if (!sOwns)
        {
            return;
        }
        Window* w = windowOf(in);
        LLFloater* floater = w ? w->floater.get() : nullptr;
        if (!floater)
        {
            return;
        }
        if (action == "close")
        {
            floater->closeFloater();
        }
        else if (action == "upload" || (action == "button" && in["name"].asString() == "ok_btn"))
        {
            upload(in["id"].asString(), *w);
        }
        else if (action == "button" && in["name"].asString() == "cancel_btn")
        {
            floater->closeFloater();
        }
        else if (action == "rect")
        {
        }
        else if (w->live || in["name"].asString() == PREVIEW_COMBO)
        {
            apply(*w, in);
        }
        else
        {
            w->pending.push_back(in);
        }
    }

    void putVector(LLSD& out, const LLVector3& v)
    {
        out.append(v.mV[VX]);
        out.append(v.mV[VZ]);
        out.append(v.mV[VY]);
    }

    void putRotation(LLSD& out, const LLQuaternion& q)
    {
        out.append(-q.mQ[VX]);
        out.append(-q.mQ[VZ]);
        out.append(-q.mQ[VY]);
        out.append(q.mQ[VW]);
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
    cf::uimodel::registerFlush(&flush);
}

bool show(const std::string& name, const LLSD& args)
{
    const char* file = fileOf(name);
    if (!sOwns || !file)
    {
        return false;
    }
    LLFloater* floater = LLFloaterReg::getInstance(name, args);
    if (!floater)
    {
        return false;
    }
    for (const auto& [id, w] : sWindows)
    {
        if (w->floater.get() == floater)
        {
            return true;
        }
    }
    const std::string id = name + ":" + std::to_string(sNextId++);
    std::unique_ptr<Window>& w = sWindows[id];
    w = std::make_unique<Window>();
    w->floater = floater->getHandle();
    w->file = file;
    w->live = name == "upload_anim_bvh";
    w->mirror.setRoot(floater);
    LLSD open = LLSD::emptyMap();
    open["kind"] = "open";
    open["id"] = id;
    open["file"] = file;
    open["title"] = floater->getCurrentTitle();
    cf::uimodel::publish(CHANNEL, open);
    return true;
}

bool rendererOwns(const LLFloater* floater)
{
    return sOwns && floater && fileOf(const_cast<LLFloater*>(floater)->getInstanceName()) != nullptr;
}

bool fromRenderer()
{
    return false;
}

LLSD cameraParams(const std::string& target, const std::string& frame, F32 distance, F32 zoom_min, F32 zoom_max)
{
    LLSD c = LLSD::emptyMap();
    c["target"] = target;
    c["frame"] = frame;
    c["distance"] = distance;
    c["zoom_min"] = zoom_min;
    c["zoom_max"] = zoom_max;
    c["fov"] = LLViewerCamera::getInstance()->getDefaultFOV();
    return c;
}

LLSD avatarPose(LLVOAvatar* avatar)
{
    LLSD pose = LLSD::emptyMap();
    const std::vector<skeleton::Joint>* joints = skeleton::load(std::string());
    if (!avatar || !joints)
    {
        return pose;
    }
    LLSD out = LLSD::emptyArray();
    for (const skeleton::Joint& definition : *joints)
    {
        LLSD j = LLSD::emptyArray();
        LLJoint* joint = avatar->getJoint(definition.name);
        putVector(j, joint ? joint->getPosition() : definition.position);
        putRotation(j, joint ? joint->getRotation() : LLQuaternion::DEFAULT);
        putVector(j, joint ? joint->getScale() : definition.scale);
        out.append(j);
    }
    pose["joints"] = out;

    LLSD weights = LLSD::emptyArray();
    const Appearance* definitions = Appearance::current();
    const std::vector<std::vector<S32>>* morph_params = definitions ? definitions->morphParams() : nullptr;
    if (morph_params)
    {
        const ESex sex = avatar->getSex();
        for (const std::vector<S32>& part : *morph_params)
        {
            LLSD w = LLSD::emptyArray();
            for (S32 param_id : part)
            {
                F32 weight = 0.f;
                if (param_id != 0)
                {
                    if (LLVisualParam* param = avatar->getVisualParam(param_id))
                    {
                        weight = (param->getSex() & sex) ? param->getWeight() : param->getDefaultWeight();
                    }
                }
                w.append(weight);
            }
            weights.append(w);
        }
    }
    pose["weights"] = weights;
    return pose;
}

std::string partName(const std::string& mesh_joint)
{
    std::string name = mesh_joint;
    if (name.size() > 1 && name[0] == 'm')
    {
        name.erase(0, 1);
    }
    while (!name.empty() && isdigit((unsigned char)name.back()))
    {
        name.pop_back();
    }
    if (!name.empty())
    {
        name[0] = (char)tolower((unsigned char)name[0]);
    }
    return name;
}
}
}
