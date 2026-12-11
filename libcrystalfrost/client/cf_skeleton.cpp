/*
 * libcrystalfrost - the avatar skeleton definition.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_skeleton.h"

#include <cstring>
#include <map>

#include "cf_event_queue.h"
#include "libcrystalfrost.h"

#include "lldir.h"
#include "llquaternion.h"
#include "llxmltree.h"

namespace cf::skeleton
{
    namespace
    {
        static_assert(sizeof(cf_avatar) == 208, "cf_avatar layout changed");
        static_assert(sizeof(cf_skeleton_joint) == 92, "cf_skeleton_joint layout changed");
        static_assert(sizeof(cf_attachment_point) == 68, "cf_attachment_point layout changed");

        std::vector<Joint>            sJoints;
        std::map<std::string, S32>    sIndex;
        bool                          sLoaded = false;
        std::vector<U8>               sPayload; // event payload, built once

        void copyName(char (&out)[32], const std::string& name)
        {
            std::memset(out, 0, sizeof(out));
            std::strncpy(out, name.c_str(), sizeof(out) - 1);
        }

        // SL (x forward, y left, z up) -> Unity (x, z, y), as for objects.
        void toUnity(const LLVector3& v, float (&out)[3])
        {
            out[0] = v.mV[VX];
            out[1] = v.mV[VZ];
            out[2] = v.mV[VY];
        }

        void toUnity(const LLQuaternion& q, float (&out)[4])
        {
            out[0] = -q.mQ[VX];
            out[1] = -q.mQ[VZ];
            out[2] = -q.mQ[VY];
            out[3] = q.mQ[VW];
        }

        // LLAvatarBoneInfo::parseXml / LLAvatarAppearance::setupBone.
        void addJoints(LLXmlTreeNode* node, S32 parent)
        {
            for (LLXmlTreeNode* child = node->getFirstChild(); child; child = node->getNextChild())
            {
                const bool bone = child->hasName("bone");
                if (!bone && !child->hasName("collision_volume"))
                {
                    continue;
                }
                Joint joint;
                child->getAttributeString("name", joint.name);
                child->getAttributeVector3("pos", joint.position);
                child->getAttributeVector3("rot", joint.rotation);
                child->getAttributeVector3("scale", joint.scale);
                child->getAttributeVector3("end", joint.end);
                child->getAttributeVector3("pivot", joint.pivot);
                std::string support;
                child->getAttributeString("support", support);
                std::string aliases;
                child->getAttributeString("aliases", aliases);
                joint.bone = bone;
                joint.extended = support == "extended";
                joint.parent = parent;
                if (joint.name == "mPelvis")
                {
                    joint.position.setZero(); // LLAvatarAppearance::buildSkeleton (SL-315)
                }
                const S32 self = static_cast<S32>(sJoints.size());
                sIndex[joint.name] = self;
                // Rigged meshes may name joints by alias (e.g. "hip", "avatar_mPelvis").
                size_t start = 0;
                while (start < aliases.size())
                {
                    size_t end = aliases.find(' ', start);
                    if (end == std::string::npos)
                    {
                        end = aliases.size();
                    }
                    if (end > start)
                    {
                        sIndex.emplace(aliases.substr(start, end - start), self);
                    }
                    start = end + 1;
                }
                sJoints.push_back(joint);
                if (parent >= 0)
                {
                    sJoints[parent].children.push_back(self);
                }
                if (bone)
                {
                    addJoints(child, self);
                }
            }
        }

        std::string characterDir(const std::string& data_dir)
        {
            const std::string& sep = gDirUtilp->getDirDelimiter();
            return data_dir + sep + "character" + sep;
        }
    }

    const std::vector<Joint>* load(const std::string& data_dir)
    {
        if (sLoaded)
        {
            return sJoints.empty() ? nullptr : &sJoints;
        }
        sLoaded = true;
        LLXmlTree tree;
        const std::string path = characterDir(data_dir) + "avatar_skeleton.xml";
        if (!tree.parseFile(path, false) || !tree.getRoot() || !tree.getRoot()->hasName("linden_skeleton"))
        {
            LL_WARNS("libcrystalfrost") << "Could not read " << path << LL_ENDL;
            return nullptr;
        }
        addJoints(tree.getRoot(), -1);
        if (sIndex.find("mPelvis") == sIndex.end())
        {
            LL_WARNS("libcrystalfrost") << "avatar_skeleton.xml has no mPelvis" << LL_ENDL;
            sJoints.clear();
            return nullptr;
        }
        return &sJoints;
    }

    S32 find(const std::string& name)
    {
        auto it = sIndex.find(name);
        return it == sIndex.end() ? -1 : it->second;
    }

    bool emit(const std::string& data_dir)
    {
        if (sPayload.empty())
        {
            const std::vector<Joint>* joints = load(data_dir);
            if (!joints)
            {
                return false;
            }

            std::vector<cf_skeleton_joint> out;
            for (const Joint& joint : *joints)
            {
                cf_skeleton_joint j{};
                copyName(j.name, joint.name);
                j.parent = joint.parent;
                j.flags = (joint.bone ? 0u : static_cast<U32>(CF_JOINT_COLLISION_VOLUME))
                        | (joint.extended ? static_cast<U32>(CF_JOINT_EXTENDED) : 0u);
                toUnity(joint.position, j.position);
                toUnity(mayaQ(joint.rotation.mV[VX], joint.rotation.mV[VY], joint.rotation.mV[VZ], LLQuaternion::XYZ),
                        j.rotation);
                toUnity(joint.scale, j.scale);
                toUnity(joint.end, j.end);
                out.push_back(j);
            }

            // Attachment points (<skeleton> section of avatar_lad.xml).
            std::vector<cf_attachment_point> points;
            LLXmlTree lad;
            const std::string lad_path = characterDir(data_dir) + "avatar_lad.xml";
            if (lad.parseFile(lad_path, false) && lad.getRoot())
            {
                LLXmlTreeNode* section = lad.getRoot()->getChildByName("skeleton");
                for (LLXmlTreeNode* node = section ? section->getChildByName("attachment_point") : nullptr;
                     node; node = section->getNextNamedChild())
                {
                    std::string name, joint_name;
                    S32 id = 0;
                    LLVector3 position, rotation;
                    node->getAttributeString("name", name);
                    node->getAttributeString("joint", joint_name);
                    node->getAttributeS32("id", id);
                    node->getAttributeVector3("position", position);
                    node->getAttributeVector3("rotation", rotation);
                    // mRoot (Avatar Center) is the avatar's root above mPelvis: -1.
                    const S32 joint = joint_name == "mRoot" ? -1 : find(joint_name);
                    if (joint < 0 && joint_name != "mRoot")
                    {
                        continue;
                    }
                    // LLVOAvatar::initAttachmentPoints: Euler degrees via setQuat.
                    LLQuaternion q;
                    q.setQuat(rotation.mV[VX] * DEG_TO_RAD, rotation.mV[VY] * DEG_TO_RAD, rotation.mV[VZ] * DEG_TO_RAD);
                    cf_attachment_point point{};
                    copyName(point.name, name);
                    point.id = id;
                    point.joint = joint;
                    toUnity(position, point.position);
                    toUnity(q, point.rotation);
                    points.push_back(point);
                }
            }
            else
            {
                LL_WARNS("libcrystalfrost") << "Could not read " << lad_path << "; no attachment points" << LL_ENDL;
            }

            cf_skeleton header{};
            header.joint_count = static_cast<S32>(out.size());
            header.attachment_count = static_cast<S32>(points.size());
            const U8* h = reinterpret_cast<const U8*>(&header);
            sPayload.insert(sPayload.end(), h, h + sizeof(header));
            const U8* j = reinterpret_cast<const U8*>(out.data());
            sPayload.insert(sPayload.end(), j, j + sizeof(cf_skeleton_joint) * out.size());
            const U8* p = reinterpret_cast<const U8*>(points.data());
            sPayload.insert(sPayload.end(), p, p + sizeof(cf_attachment_point) * points.size());
            LL_INFOS("libcrystalfrost") << "Avatar skeleton: " << out.size() << " joints, "
                                     << points.size() << " attachment points" << LL_ENDL;
        }

        Event event;
        event.type = CF_EVENT_AVATAR_SKELETON;
        event.data = sPayload;
        events().push(std::move(event));
        return true;
    }
}
