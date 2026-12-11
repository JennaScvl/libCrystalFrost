/*
 * libcrystalfrost - system avatar body definitions (see cf_appearance.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_appearance.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <set>

#include "cf_event_queue.h"
#include "cf_skeleton.h"
#include "libcrystalfrost.h"

#include "indra_constants.h"
#include "lldir.h"
#include "llfile.h"
#include "llprimitive.h"
#include "llquantize.h"
#include "llquaternion.h"
#include "llxmltree.h"
#include "message.h"
#include "message_prehash.h"

namespace cf
{
    namespace
    {
        static_assert(sizeof(cf_avatar_mesh_part) == 100, "cf_avatar_mesh_part layout changed");
        static_assert(sizeof(cf_avatar_skin) == 8, "cf_avatar_skin layout changed");
        static_assert(sizeof(cf_avatar_bone) == 16, "cf_avatar_bone layout changed");
        static_assert(sizeof(cf_avatar_morph_vertex) == 28, "cf_avatar_morph_vertex layout changed");

        constexpr U8  SEX_FEMALE = 0x01;
        constexpr U8  SEX_MALE = 0x02;
        constexpr U8  SEX_BOTH = 0x03;
        constexpr S32 GROUP_TWEAKABLE = 0;           // VISUAL_PARAM_GROUP_TWEAKABLE
        constexpr S32 GROUP_TRANSMIT_NOT_TWEAKABLE = 3;
        constexpr S32 MAX_JOINTS_PER_MESH = 15;      // LL_CHARACTER_MAX_JOINTS_PER_MESH

        LLVector3 toUnity(const LLVector3& v)
        {
            return LLVector3(v.mV[VX], v.mV[VZ], v.mV[VY]);
        }

        void put(float (&out)[3], const LLVector3& v)
        {
            out[0] = v.mV[0];
            out[1] = v.mV[1];
            out[2] = v.mV[2];
        }

        template <typename T>
        void append(std::vector<U8>& out, const T* data, size_t count)
        {
            const U8* bytes = reinterpret_cast<const U8*>(data);
            out.insert(out.end(), bytes, bytes + sizeof(T) * count);
        }

        // Little-endian binary reader over a whole file.
        struct Reader
        {
            std::vector<U8> data;
            size_t          pos = 0;
            bool            ok = true;

            bool open(const std::string& path)
            {
                llifstream file(path, std::ios::in | std::ios::binary);
                if (!file.is_open())
                {
                    return false;
                }
                data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
                return !data.empty();
            }
            bool bytes(void* out, size_t n)
            {
                if (!ok || pos + n > data.size())
                {
                    ok = false;
                    return false;
                }
                std::memcpy(out, data.data() + pos, n);
                pos += n;
                return true;
            }
            template <typename T> T get()
            {
                T value{};
                bytes(&value, sizeof(T));
                return value;
            }
            LLVector3 vec3()
            {
                LLVector3 v;
                bytes(v.mV, 12);
                return v;
            }
            bool atEnd() const { return pos >= data.size(); }
        };
    }

    // ---- definitions ------------------------------------------------------------

    struct Appearance::Definitions
    {
        struct Driven
        {
            S32 id;
            F32 min1, max1, max2, min2;
        };
        struct JointDelta
        {
            S32       joint;
            LLVector3 scale;      // SL axes
            LLVector3 position;
            bool      hasPosition = true;   // param_skeleton: the bone had an "offset" (mHasPositionDeformation)
        };
        struct Param
        {
            S32 id = 0;
            S32 group = 0;
            U8  sex = SEX_BOTH;
            F32 min = 0.f, max = 1.f, def = 0.f;
            std::string name;                        // first definition's
            bool crossWearable = false;
            S32  type = CF_VISUAL_PARAM_OTHER;       // cf_visual_param_type
            bool driver = false;
            std::vector<Driven> driven;
            std::vector<JointDelta> skeleton;        // param_skeleton bones
            std::vector<JointDelta> volumes;         // param_morph volume morphs
            std::vector<std::pair<S32, S32>> morphs; // (part, morph index)
        };
        struct Part
        {
            std::string type;
            S32         bake = 0;
            S32         attachJoint = -1;
            bool        skinned = false;
            LLVector3   position;
            LLQuaternion rotation;
            LLVector3   scale{ 1.f, 1.f, 1.f };
            std::vector<cf_object_vertex> vertices;
            std::vector<cf_avatar_skin>   skin;
            std::vector<cf_avatar_bone>   bones;
            struct Lod
            {
                F32              minPixelArea = 0.f;
                std::vector<U32> indices;
            };
            std::vector<Lod> lods;
            struct Morph
            {
                std::string name;
                std::vector<cf_avatar_morph_vertex> vertices;
            };
            std::vector<Morph> morphs;
            std::map<std::string, S32> morphIndex;
        };

        std::map<S32, Param> params;
        std::vector<S32>     transmitted;    // ascending ID
        std::vector<Part>    parts;
        std::vector<U8>      meshesPayload;
        std::vector<std::vector<S32>> morphParams;   // per part, per morph: the driving visual param (0: none)
    };

    namespace
    {
        using Defs = Appearance::Definitions;

        S32 bakeForMesh(const std::string& type)
        {
            if (type == "hairMesh") return CF_BAKE_HAIR;
            if (type == "headMesh" || type == "eyelashMesh") return CF_BAKE_HEAD;
            if (type == "upperBodyMesh") return CF_BAKE_UPPER;
            if (type == "lowerBodyMesh") return CF_BAKE_LOWER;
            if (type == "eyeBallLeftMesh" || type == "eyeBallRightMesh") return CF_BAKE_EYES;
            if (type == "skirtMesh") return CF_BAKE_SKIRT;
            return CF_BAKE_HEAD;
        }

        // LLAvatarAppearance::buildCharacter: where each mesh hangs.
        S32 attachJointForMesh(const std::string& type)
        {
            if (type == "hairMesh") return skeleton::find("mSkull");
            if (type == "eyeBallLeftMesh") return skeleton::find("mEyeLeft");
            if (type == "eyeBallRightMesh") return skeleton::find("mEyeRight");
            return -1; // mRoot
        }

        // LLPolyMeshSharedData::loadMesh. `lod`: faces only, indexing the reference mesh.
        bool loadLlm(const std::string& path, bool lod, Defs::Part& part, std::vector<U32>& faces,
                     std::vector<std::string>& skin_joints, std::vector<F32>& weights)
        {
            Reader in;
            if (!in.open(path) || in.data.size() < 24
                || std::strncmp(reinterpret_cast<const char*>(in.data.data()), "Linden Binary Mesh 1.0", 22) != 0)
            {
                LL_WARNS("libcrystalfrost") << "Not a Linden binary mesh: " << path << LL_ENDL;
                return false;
            }
            in.pos = 24;
            const U8 has_weights = in.get<U8>();
            const U8 has_detail = in.get<U8>();
            const LLVector3 position = in.vec3();
            const LLVector3 angles = in.vec3();
            const U8 order = in.get<U8>();
            const LLVector3 scale = in.vec3();
            if (!lod)
            {
                part.skinned = has_weights != 0;
                part.position = position;
                part.rotation = mayaQ(angles.mV[0], angles.mV[1], angles.mV[2], (LLQuaternion::Order)order);
                part.scale = scale;

                const U16 count = in.get<U16>();
                std::vector<LLVector3> coords(count), normals(count), binormals(count);
                std::vector<F32> uvs(static_cast<size_t>(count) * 2);
                for (U16 i = 0; i < count; ++i) coords[i] = in.vec3();
                for (U16 i = 0; i < count; ++i) normals[i] = in.vec3();
                for (U16 i = 0; i < count; ++i) binormals[i] = in.vec3();
                in.bytes(uvs.data(), uvs.size() * sizeof(F32));
                if (has_detail)
                {
                    std::vector<F32> detail(static_cast<size_t>(count) * 2);
                    in.bytes(detail.data(), detail.size() * sizeof(F32));
                }
                if (has_weights)
                {
                    weights.resize(count);
                    in.bytes(weights.data(), weights.size() * sizeof(F32));
                }
                part.vertices.resize(count);
                for (U16 i = 0; i < count; ++i)
                {
                    cf_object_vertex& v = part.vertices[i];
                    const LLVector3 p = toUnity(coords[i]);
                    const LLVector3 n = toUnity(normals[i]);
                    v.px = p.mV[0]; v.py = p.mV[1]; v.pz = p.mV[2];
                    v.nx = n.mV[0]; v.ny = n.mV[1]; v.nz = n.mV[2];
                    v.u = uvs[i * 2];
                    v.v = uvs[i * 2 + 1];
                }
            }

            const U16 face_count = in.get<U16>();
            faces.clear();
            faces.reserve(static_cast<size_t>(face_count) * 3);
            for (U16 f = 0; f < face_count; ++f)
            {
                S16 tri[3];
                in.bytes(tri, sizeof(tri));
                // Swapping axes mirrors space: reverse the winding (as for objects).
                faces.push_back(static_cast<U16>(tri[0]));
                faces.push_back(static_cast<U16>(tri[2]));
                faces.push_back(static_cast<U16>(tri[1]));
            }

            if (!lod)
            {
                if (has_weights)
                {
                    const U16 joints = in.get<U16>();
                    skin_joints.resize(joints);
                    for (U16 j = 0; j < joints; ++j)
                    {
                        char name[65] = {};
                        in.bytes(name, 64);
                        skin_joints[j] = name;
                    }
                }
                // Morph targets until "End Morphs" (LLPolyMorphData::loadBinary).
                while (in.ok && !in.atEnd())
                {
                    char name[65] = {};
                    if (!in.bytes(name, 64) || !std::strcmp(name, "End Morphs"))
                    {
                        break;
                    }
                    const S32 count = in.get<S32>();
                    if (count < 0 || count > 100000)
                    {
                        in.ok = false;
                        break;
                    }
                    Defs::Part::Morph morph;
                    morph.name = name;
                    morph.vertices.resize(count);
                    for (S32 v = 0; v < count; ++v)
                    {
                        const U32 index = in.get<U32>();
                        const LLVector3 coord = in.vec3();
                        const LLVector3 normal = in.vec3();
                        in.vec3();                // binormal
                        in.get<F32>(); in.get<F32>(); // texture coordinate delta (not supported by blend shapes)
                        cf_avatar_morph_vertex& out = morph.vertices[v];
                        out.index = index;
                        put(out.position, toUnity(coord));
                        put(out.normal, toUnity(normal));
                    }
                    part.morphIndex[morph.name] = static_cast<S32>(part.morphs.size());
                    part.morphs.push_back(std::move(morph));
                }
            }
            if (!in.ok)
            {
                LL_WARNS("libcrystalfrost") << "Truncated or invalid mesh: " << path << LL_ENDL;
            }
            return in.ok || !faces.empty();
        }

        // Sum of base-skeleton pivots from the joint to the root (totalSkinOffset).
        LLVector3 totalSkinOffset(const std::vector<skeleton::Joint>& joints, S32 joint)
        {
            LLVector3 total;
            for (S32 j = joint; j >= 0; j = joints[j].parent)
            {
                if (!joints[j].extended)
                {
                    total += joints[j].pivot;
                }
            }
            return total;
        }

        // getBaseSkeletonAncestor; -1 is mRoot.
        S32 baseAncestor(const std::vector<skeleton::Joint>& joints, S32 joint)
        {
            S32 ancestor = joints[joint].parent;
            while (ancestor >= 0 && joints[ancestor].parent >= 0 && joints[ancestor].extended)
            {
                ancestor = joints[ancestor].parent;
            }
            return ancestor;
        }

        // LLAvatarJointMesh::setupJoint: the mesh's joint palette, in skeleton
        // traversal order, each skin joint preceded by its base ancestor
        // unless that is the previous entry. -1 is mRoot.
        std::vector<S32> buildPalette(const std::vector<skeleton::Joint>& joints, const std::vector<std::string>& skin)
        {
            std::vector<S32> skin_index;
            for (const std::string& name : skin)
            {
                skin_index.push_back(skeleton::find(name));
            }
            std::vector<S32> palette;
            std::function<void(S32)> visit = [&](S32 joint)
            {
                if (joint >= 0)
                {
                    for (S32 s : skin_index)
                    {
                        if (s != joint)
                        {
                            continue;
                        }
                        const S32 ancestor = baseAncestor(joints, joint);
                        if (palette.empty() || palette.back() != ancestor)
                        {
                            palette.push_back(ancestor);
                        }
                        palette.push_back(joint);
                    }
                }
                if (joint < 0)
                {
                    visit(0); // mRoot's child: mPelvis
                    return;
                }
                for (S32 child : joints[joint].children)
                {
                    visit(child);
                }
            };
            visit(-1);
            return palette;
        }

    }

    Appearance::Appearance() = default;
    namespace
    {
        const Appearance* sCurrent = nullptr;
    }

    Appearance::~Appearance()
    {
        if (sCurrent == this)
        {
            sCurrent = nullptr;
        }
    }

    const Appearance* Appearance::current()
    {
        return sCurrent;
    }

    void Appearance::init(const std::string& data_dir)
    {
        mDataDir = data_dir;
        sCurrent = this;
    }

    bool Appearance::loadDefinitions()
    {
        if (mDefsTried)
        {
            return mDefs != nullptr;
        }
        mDefsTried = true;
        const std::vector<skeleton::Joint>* joints = skeleton::load(mDataDir);
        if (!joints)
        {
            return false;
        }
        const std::string& sep = gDirUtilp->getDirDelimiter();
        const std::string dir = mDataDir + sep + "character" + sep;
        LLXmlTree lad;
        if (!lad.parseFile(dir + "avatar_lad.xml", false) || !lad.getRoot())
        {
            LL_WARNS("libcrystalfrost") << "Could not read " << dir << "avatar_lad.xml" << LL_ENDL;
            return false;
        }
        auto defs = std::make_unique<Definitions>();

        // Meshes (lod 0 full, referencing LODs as extra triangle lists).
        std::map<std::string, S32> part_by_type;
        std::map<S32, std::vector<std::string>> skin_by_part;
        std::map<S32, std::vector<F32>> weights_by_part;
        struct LodFile { S32 part; S32 lod; F32 area; std::string file; };
        std::vector<LodFile> lod_files;
        for (LLXmlTreeNode* node = lad.getRoot()->getChildByName("mesh"); node;
             node = lad.getRoot()->getNextNamedChild())
        {
            std::string type, file, reference;
            S32 lod = 0;
            F32 width = 0.f;
            node->getAttributeString("type", type);
            node->getAttributeString("file_name", file);
            node->getAttributeS32("lod", lod);
            node->getAttributeF32("min_pixel_width", width);
            const bool has_reference = node->getAttributeString("reference", reference);
            if (lod == 0)
            {
                Definitions::Part part;
                part.type = type;
                part.bake = bakeForMesh(type);
                part.attachJoint = attachJointForMesh(type);
                std::vector<U32> faces;
                std::vector<std::string> skin;
                std::vector<F32> weights;
                if (!loadLlm(dir + file, false, part, faces, skin, weights))
                {
                    continue;
                }
                part.lods.push_back({ width * width, std::move(faces) });
                const S32 index = static_cast<S32>(defs->parts.size());
                part_by_type[type] = index;
                skin_by_part[index] = std::move(skin);
                weights_by_part[index] = std::move(weights);
                defs->parts.push_back(std::move(part));
            }
            else if (has_reference)
            {
                auto part = part_by_type.find(type);
                if (part != part_by_type.end())
                {
                    lod_files.push_back({ part->second, lod, width * width, file });
                }
            }
            // A LOD without a reference (the eyes' lod 1) is a separate low-poly
            // mesh; the eyes stay at lod 0.
        }
        std::sort(lod_files.begin(), lod_files.end(),
                  [](const LodFile& a, const LodFile& b) { return a.part != b.part ? a.part < b.part : a.lod < b.lod; });
        for (const LodFile& lod : lod_files)
        {
            Definitions::Part& part = defs->parts[lod.part];
            std::vector<U32> faces;
            std::vector<std::string> unused_skin;
            std::vector<F32> unused_weights;
            if (loadLlm(dir + lod.file, true, part, faces, unused_skin, unused_weights))
            {
                part.lods.push_back({ lod.area, std::move(faces) });
            }
        }

        // Skin: palette per part and each vertex's two palette entries.
        for (S32 p = 0; p < static_cast<S32>(defs->parts.size()); ++p)
        {
            Definitions::Part& part = defs->parts[p];
            if (!part.skinned)
            {
                continue;
            }
            std::vector<S32> palette = buildPalette(*joints, skin_by_part[p]);
            if (palette.size() > static_cast<size_t>(MAX_JOINTS_PER_MESH))
            {
                palette.resize(MAX_JOINTS_PER_MESH);
            }
            if (palette.empty())
            {
                part.skinned = false;
                continue;
            }
            for (S32 joint : palette)
            {
                cf_avatar_bone bone{};
                bone.joint = joint;
                put(bone.bind_position, toUnity(joint >= 0 ? totalSkinOffset(*joints, joint) : LLVector3::zero));
                part.bones.push_back(bone);
            }
            const S32 last = static_cast<S32>(palette.size()) - 1;
            const std::vector<F32>& weights = weights_by_part[p];
            part.skin.resize(part.vertices.size());
            for (size_t v = 0; v < part.vertices.size(); ++v)
            {
                // avatarSkinV.glsl: blend palette[floor(w)] and palette[floor(w) + 1] by fract(w).
                const F32 w = v < weights.size() ? weights[v] : 0.f;
                const S32 i = llclamp(static_cast<S32>(std::floor(w)), 0, last);
                const S32 next = llmin(i + 1, last);
                part.skin[v].bone0 = static_cast<U16>(i);
                part.skin[v].bone1 = static_cast<U16>(next);
                part.skin[v].weight1 = w - std::floor(w);
            }
        }

        // Visual parameters, anywhere in the file (LLAvatarAppearance registers them all).
        std::function<void(LLXmlTreeNode*, const std::string&)> walk = [&](LLXmlTreeNode* node, const std::string& mesh_type)
        {
            for (LLXmlTreeNode* child = node->getFirstChild(); child; child = node->getNextChild())
            {
                std::string type = mesh_type;
                if (child->hasName("mesh"))
                {
                    S32 lod = 0;
                    child->getAttributeS32("lod", lod);
                    child->getAttributeString("type", type);
                    if (lod != 0)
                    {
                        continue;
                    }
                }
                if (!child->hasName("param"))
                {
                    walk(child, type);
                    continue;
                }
                S32 id = 0;
                if (!child->getAttributeS32("id", id))
                {
                    continue;
                }
                auto [it, inserted] = defs->params.try_emplace(id);
                Definitions::Param& param = it->second;
                std::string name;
                child->getAttributeString("name", name);
                if (inserted)
                {
                    param.id = id;
                    child->getAttributeS32("group", param.group);
                    std::string sex;
                    if (child->getAttributeString("sex", sex))
                    {
                        param.sex = sex == "male" ? SEX_MALE : sex == "female" ? SEX_FEMALE : SEX_BOTH;
                    }
                    child->getAttributeF32("value_min", param.min);
                    child->getAttributeF32("value_max", param.max);
                    F32 def = 0.f;
                    child->getAttributeF32("value_default", def);
                    param.def = llclamp(def, param.min, param.max);
                    param.name = name;
                    bool cross_wearable = false;
                    if (child->getAttributeBOOL("cross_wearable", cross_wearable))
                    {
                        param.crossWearable = cross_wearable;
                    }
                }

                if (LLXmlTreeNode* morph = child->getChildByName("param_morph"))
                {
                    param.type = CF_VISUAL_PARAM_MORPH;
                    auto part = part_by_type.find(type);
                    if (part != part_by_type.end())
                    {
                        const Definitions::Part& p = defs->parts[part->second];
                        auto morph_index = p.morphIndex.find(name);
                        if (morph_index != p.morphIndex.end())
                        {
                            param.morphs.emplace_back(part->second, morph_index->second);
                        }
                    }
                    for (LLXmlTreeNode* volume = morph->getChildByName("volume_morph"); volume;
                         volume = morph->getNextNamedChild())
                    {
                        std::string volume_name;
                        volume->getAttributeString("name", volume_name);
                        const S32 joint = skeleton::find(volume_name);
                        if (joint < 0)
                        {
                            continue;
                        }
                        Definitions::JointDelta delta{ joint, LLVector3::zero, LLVector3::zero };
                        volume->getAttributeVector3("scale", delta.scale);
                        volume->getAttributeVector3("pos", delta.position);
                        param.volumes.push_back(delta);
                    }
                }
                else if (LLXmlTreeNode* bones = child->getChildByName("param_skeleton"))
                {
                    param.type = CF_VISUAL_PARAM_SKELETAL;
                    for (LLXmlTreeNode* bone = bones->getChildByName("bone"); bone; bone = bones->getNextNamedChild())
                    {
                        std::string bone_name;
                        bone->getAttributeString("name", bone_name);
                        const S32 joint = skeleton::find(bone_name);
                        if (joint < 0)
                        {
                            continue;
                        }
                        Definitions::JointDelta delta{ joint, LLVector3::zero, LLVector3::zero };
                        bone->getAttributeVector3("scale", delta.scale);
                        delta.hasPosition = bone->getAttributeVector3("offset", delta.position);
                        param.skeleton.push_back(delta);
                    }
                }
                else if (LLXmlTreeNode* driver = child->getChildByName("param_driver"))
                {
                    param.type = CF_VISUAL_PARAM_DRIVER;
                    param.driver = true;
                    for (LLXmlTreeNode* driven = driver->getChildByName("driven"); driven;
                         driven = driver->getNextNamedChild())
                    {
                        // LLDriverParamInfo::parseXml defaults.
                        Definitions::Driven d{ 0, param.min, param.max, param.max, param.max };
                        if (!driven->getAttributeS32("id", d.id))
                        {
                            continue;
                        }
                        driven->getAttributeF32("min1", d.min1);
                        driven->getAttributeF32("max1", d.max1);
                        driven->getAttributeF32("max2", d.max2);
                        driven->getAttributeF32("min2", d.min2);
                        param.driven.push_back(d);
                    }
                }
            }
        };
        walk(lad.getRoot(), std::string());

        for (const auto& entry : defs->params)
        {
            if (entry.second.group == GROUP_TWEAKABLE || entry.second.group == GROUP_TRANSMIT_NOT_TWEAKABLE)
            {
                defs->transmitted.push_back(entry.first);
            }
        }

        // CF_EVENT_AVATAR_MESHES payload.
        std::vector<U8>& out = defs->meshesPayload;
        cf_avatar_meshes header{ static_cast<S32>(defs->parts.size()) };
        append(out, &header, 1);
        for (const Definitions::Part& part : defs->parts)
        {
            cf_avatar_mesh_part p{};
            std::strncpy(p.name, part.type.c_str(), sizeof(p.name) - 1);
            p.bake = part.bake;
            p.attach_joint = part.attachJoint;
            p.skinned = part.skinned ? 1 : 0;
            put(p.position, toUnity(part.position));
            p.rotation[0] = -part.rotation.mQ[VX];
            p.rotation[1] = -part.rotation.mQ[VZ];
            p.rotation[2] = -part.rotation.mQ[VY];
            p.rotation[3] = part.rotation.mQ[VW];
            put(p.scale, toUnity(part.scale));
            p.vertex_count = static_cast<S32>(part.vertices.size());
            p.bone_count = part.skinned ? static_cast<S32>(part.bones.size()) : 0;
            p.lod_count = static_cast<S32>(part.lods.size());
            p.morph_count = static_cast<S32>(part.morphs.size());
            append(out, &p, 1);
            append(out, part.vertices.data(), part.vertices.size());
            if (part.skinned)
            {
                append(out, part.skin.data(), part.skin.size());
                append(out, part.bones.data(), part.bones.size());
            }
            for (const Definitions::Part::Lod& lod : part.lods)
            {
                cf_avatar_lod l{ lod.minPixelArea, static_cast<S32>(lod.indices.size()) };
                append(out, &l, 1);
                append(out, lod.indices.data(), lod.indices.size());
            }
            for (const Definitions::Part::Morph& morph : part.morphs)
            {
                cf_avatar_morph m{};
                std::strncpy(m.name, morph.name.c_str(), sizeof(m.name) - 1);
                m.vertex_count = static_cast<S32>(morph.vertices.size());
                append(out, &m, 1);
                append(out, morph.vertices.data(), morph.vertices.size());
            }
        }

        // Which visual parameter drives each morph (a param_morph named like the morph, in that mesh's section;
        // the highest ID wins when several do).
        defs->morphParams.resize(defs->parts.size());
        for (size_t p = 0; p < defs->parts.size(); ++p)
        {
            defs->morphParams[p].assign(defs->parts[p].morphs.size(), 0);
        }
        for (const auto& entry : defs->params)
        {
            for (const auto& morph : entry.second.morphs)
            {
                defs->morphParams[morph.first][morph.second] = entry.first;
            }
        }

        LL_INFOS("libcrystalfrost") << "Avatar definitions: " << defs->parts.size() << " body parts, "
                                 << defs->params.size() << " visual params (" << defs->transmitted.size()
                                 << " transmitted)" << LL_ENDL;
        mDefs = std::move(defs);
        return true;
    }

    bool Appearance::emitMeshes()
    {
        if (!loadDefinitions())
        {
            return false;
        }
        Event event;
        event.type = CF_EVENT_AVATAR_MESHES;
        event.data = mDefs->meshesPayload;
        events().push(std::move(event));
        return true;
    }

    const std::vector<std::vector<S32>>* Appearance::morphParams() const
    {
        return mDefs ? &mDefs->morphParams : nullptr;
    }

    // ---- renderer visual parameters (CF_EVENT_VISUAL_PARAMS) ----------------------------------------------

    namespace
    {
        static_assert(sizeof(cf_visual_params) == 16, "cf_visual_params is 16 bytes (libcrystalfrost.h)");
        static_assert(sizeof(cf_visual_param) == 112, "cf_visual_param is 112 bytes (libcrystalfrost.h)");
        static_assert(sizeof(cf_visual_param_driven) == 24, "cf_visual_param_driven is 24 bytes (libcrystalfrost.h)");
        static_assert(sizeof(cf_visual_param_morph) == 8, "cf_visual_param_morph is 8 bytes (libcrystalfrost.h)");
        static_assert(sizeof(cf_visual_param_joint) == 32, "cf_visual_param_joint is 32 bytes (libcrystalfrost.h)");

        constexpr U32 VISUAL_PARAM_TABLE_SERIAL = 1;

        std::string lowered(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }
    }

    const Appearance::VisualParamTable* Appearance::visualParamTable(const std::vector<std::string>& roots) const
    {
        if (!mParamTable)
        {
            mParamTable = buildVisualParamTable(roots, false);
        }
        return mParamTable.get();
    }

    // API 71: every avatar_lad.xml parameter (the appearance editor's self preview; cf_wearable_bridge.h).
    const Appearance::VisualParamTable* Appearance::fullVisualParamTable() const
    {
        if (!mFullParamTable)
        {
            mFullParamTable = buildVisualParamTable({}, true);
        }
        return mFullParamTable.get();
    }

    std::unique_ptr<Appearance::VisualParamTable> Appearance::buildVisualParamTable(const std::vector<std::string>& roots,
                                                                                    bool all) const
    {
        const std::vector<skeleton::Joint>* joints = skeleton::load(mDataDir);
        if (!mDefs || !joints)
        {
            return nullptr;
        }
        auto table = std::make_unique<VisualParamTable>();

        // Joint numbers (LLAvatarAppearance::setupBone): bones in the skeleton's depth-first order, then the
        // collision volumes in theirs, after the bones.
        std::vector<S32> joint_number(joints->size(), -1);
        for (size_t j = 0; j < joints->size(); ++j)
        {
            if ((*joints)[j].bone)
            {
                joint_number[j] = table->boneCount++;
            }
        }
        S32 volume_count = 0;
        for (size_t j = 0; j < joints->size(); ++j)
        {
            if (!(*joints)[j].bone)
            {
                joint_number[j] = table->boneCount + volume_count++;
            }
        }

        // The named parameters (LLCharacter::getVisualParam(name): case-insensitive), then what drivers drive.
        std::map<std::string, std::vector<S32>> by_name;
        for (const auto& entry : mDefs->params)
        {
            by_name[lowered(entry.second.name)].push_back(entry.first);
        }
        std::set<S32> root_ids;
        std::vector<S32> pending;
        if (all)
        {
            for (const auto& entry : mDefs->params)
            {
                root_ids.insert(entry.first);
                pending.push_back(entry.first);
            }
        }
        for (const std::string& name : roots)
        {
            auto found = by_name.find(lowered(name));
            if (found == by_name.end() || found->second.size() != 1)
            {
                table->missing.push_back(name);
                continue;
            }
            if (root_ids.insert(found->second.front()).second)
            {
                pending.push_back(found->second.front());
            }
        }
        table->roots = static_cast<S32>(root_ids.size());
        std::set<S32> ids;
        while (!pending.empty())
        {
            const S32 id = pending.back();
            pending.pop_back();
            if (!ids.insert(id).second)
            {
                continue;
            }
            for (const Definitions::Driven& driven : mDefs->params.at(id).driven)
            {
                if (mDefs->params.count(driven.id))     // LLDriverParam::linkDrivenParams skips unknown IDs
                {
                    pending.push_back(driven.id);
                }
            }
        }
        table->ids.assign(ids.begin(), ids.end());
        std::map<S32, S32> index_of;
        for (size_t i = 0; i < table->ids.size(); ++i)
        {
            index_of[table->ids[i]] = static_cast<S32>(i);
        }

        table->ownedMorphs.resize(mDefs->parts.size());
        for (size_t p = 0; p < mDefs->parts.size(); ++p)
        {
            table->ownedMorphs[p].assign(mDefs->parts[p].morphs.size(), 0);
        }
        table->ownedSkeletonJoints.assign(joints->size(), 0);
        table->groups.resize(table->ids.size());
        table->types.resize(table->ids.size());
        table->drivenByTable.assign(table->ids.size(), 0);

        std::vector<U8>& out = table->payload;
        cf_visual_params header{};
        header.serial = VISUAL_PARAM_TABLE_SERIAL;
        header.param_count = static_cast<S32>(table->ids.size());
        header.bone_count = table->boneCount;
        append(out, &header, 1);
        for (size_t i = 0; i < table->ids.size(); ++i)
        {
            const Definitions::Param& param = mDefs->params.at(table->ids[i]);
            table->groups[i] = param.group;
            table->types[i] = static_cast<U8>(param.type);
            ++table->typeCounts[param.type];

            std::vector<cf_visual_param_driven> driven;
            for (const Definitions::Driven& d : param.driven)
            {
                auto index = index_of.find(d.id);
                if (index == index_of.end())
                {
                    continue;
                }
                cf_visual_param_driven entry{};
                entry.id = d.id;
                entry.index = index->second;
                entry.min1 = d.min1;
                entry.max1 = d.max1;
                entry.max2 = d.max2;
                entry.min2 = d.min2;
                driven.push_back(entry);
                table->drivenByTable[index->second] = 1;
            }

            std::vector<cf_visual_param_morph> morphs;
            for (const auto& morph : param.morphs)
            {
                morphs.push_back({ morph.first, morph.second });
                table->ownedMorphs[morph.first][morph.second] = 1;
            }

            // LLPolyMorphTarget::setInfo: volume morphs name collision volumes.
            std::vector<cf_visual_param_joint> volumes;
            for (const Definitions::JointDelta& delta : param.volumes)
            {
                if ((*joints)[delta.joint].bone)
                {
                    continue;
                }
                cf_visual_param_joint entry{};
                entry.joint = joint_number[delta.joint];
                entry.flags = CF_VISUAL_PARAM_JOINT_SCALE | CF_VISUAL_PARAM_JOINT_POSITION;
                put(entry.scale, delta.scale);
                put(entry.position, delta.position);
                volumes.push_back(entry);
                table->ownedSkeletonJoints[delta.joint] = 1;
            }

            // LLPolySkeletalDistortion::setInfo: each bone's scale delta, its collision volume children's scale
            // (their scale then, the skeleton's) times it, and the bone's offset; later entries replace earlier ones.
            std::map<S32, cf_visual_param_joint> distortion;   // by joint number
            for (const Definitions::JointDelta& delta : param.skeleton)
            {
                cf_visual_param_joint& entry = distortion[joint_number[delta.joint]];
                entry.joint = joint_number[delta.joint];
                entry.flags |= CF_VISUAL_PARAM_JOINT_SCALE;
                put(entry.scale, delta.scale);
                table->ownedSkeletonJoints[delta.joint] = 1;
                for (S32 child : (*joints)[delta.joint].children)
                {
                    if ((*joints)[child].bone)
                    {
                        continue;
                    }
                    LLVector3 scale = (*joints)[child].scale;
                    scale.scaleVec(delta.scale);
                    cf_visual_param_joint& inherited = distortion[joint_number[child]];
                    inherited.joint = joint_number[child];
                    inherited.flags |= CF_VISUAL_PARAM_JOINT_SCALE;
                    put(inherited.scale, scale);
                    table->ownedSkeletonJoints[child] = 1;
                }
                if (delta.hasPosition)
                {
                    entry.flags |= CF_VISUAL_PARAM_JOINT_POSITION;
                    put(entry.position, delta.position);
                }
            }

            cf_visual_param record{};
            record.id = param.id;
            record.type = param.type;
            record.group = param.group;
            record.flags = (param.crossWearable ? static_cast<U32>(CF_VISUAL_PARAM_CROSS_WEARABLE) : 0u)
                         | (root_ids.count(param.id) ? static_cast<U32>(CF_VISUAL_PARAM_ROOT) : 0u);
            std::strncpy(record.name, param.name.c_str(), sizeof(record.name) - 1);
            record.min_weight = param.min;
            record.max_weight = param.max;
            record.default_weight = param.def;
            record.sex = param.sex;
            record.driven_count = static_cast<S32>(driven.size());
            record.morph_count = static_cast<S32>(morphs.size());
            record.volume_count = static_cast<S32>(volumes.size());
            record.joint_count = static_cast<S32>(distortion.size());
            append(out, &record, 1);
            append(out, driven.data(), driven.size());
            append(out, morphs.data(), morphs.size());
            append(out, volumes.data(), volumes.size());
            for (const auto& entry : distortion)
            {
                append(out, &entry.second, 1);
            }
        }

        std::map<S32, std::pair<std::string, S32>> owned;   // by joint number: name, skeleton index
        for (size_t j = 0; j < joints->size(); ++j)
        {
            if (table->ownedSkeletonJoints[j])
            {
                owned[joint_number[j]] = { (*joints)[j].name, static_cast<S32>(j) };
            }
        }
        for (const auto& entry : owned)
        {
            table->ownedJoints.push_back(entry.first);
            table->ownedJointNames.push_back(entry.second.first);
            table->ownedJointSkeletonIndex.push_back(entry.second.second);
        }

        // The library holds group 1 parameters at rest by their table drivers (cf_animation_emit.cpp); say so if a
        // driver outside the table drives one.
        S32 outside_drivers = 0;
        for (const auto& entry : mDefs->params)
        {
            if (index_of.count(entry.first))
            {
                continue;
            }
            for (const Definitions::Driven& d : entry.second.driven)
            {
                if (index_of.count(d.id))
                {
                    ++outside_drivers;
                }
            }
        }
        if (outside_drivers > 0 && !all)
        {
            LL_WARNS("libcrystalfrost") << "Renderer visual parameters: " << outside_drivers
                                     << " driven entries of parameters outside the table drive table parameters" << LL_ENDL;
        }

        // A blend shape belongs to one parameter (morphParams(): the highest ID naming it); say so if a table
        // morph shares one with a parameter outside the table.
        S32 shared = 0;
        for (size_t p = 0; p < table->ownedMorphs.size(); ++p)
        {
            for (size_t m = 0; m < table->ownedMorphs[p].size(); ++m)
            {
                if (table->ownedMorphs[p][m] && !index_of.count(mDefs->morphParams[p][m]))
                {
                    ++shared;
                }
            }
        }
        if (shared > 0)
        {
            LL_WARNS("libcrystalfrost") << "Renderer visual parameters: " << shared
                                     << " blend shapes are also named by parameters outside the table" << LL_ENDL;
        }
        for (const std::string& name : table->missing)
        {
            LL_WARNS("libcrystalfrost") << "Renderer visual parameters: no single visual parameter named " << name
                                     << LL_ENDL;
        }
        return table;
    }
}
