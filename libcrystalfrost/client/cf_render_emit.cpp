/*
 * libcrystalfrost - the render bridge (see cf_render_emit.h).
 *
 * The geometry packing and face classification are the ones the old
 * client/cf_objects.cpp did (Firestorm's GL-side rules), now fed from the
 * ported LLVOVolume / LLVolume / LLTextureEntry / LLMeshSkinInfo / LLVOAvatar.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_render_emit.h"
#include "glm/gtc/type_ptr.hpp"
#include "llviewerdisplay.h"
#include "llappviewer.h"
#include "llagentcamera.h"
#include "rlvhandler.h"

#include <cmath>
#include <cstring>
#include <map>
#include <tuple>
#include <sstream>

#include "cf_appearance.h"
#include "cf_event_queue.h"
#include "cf_media_bridge.h"
#include "cf_object_keys.h"
#include "cf_skeleton.h"
#include "cf_textures.h"
#include "libcrystalfrost.h"

#include "llavatarappearancedefines.h"
#include "llgltfmaterial.h"
#include "llmodel.h"            // LLMeshSkinInfo
#include "llprimitive.h"
#include "lltextureentry.h"
#include "llvisualparam.h"
#include "llvolumemgr.h"

#include "llagent.h"
#include "llagentwearables.h"
#include "llcontrolavatar.h"
#include "llappearancemgr.h"
#include "lldrawable.h"
#include "llkeyframemotion.h"
#include "llmotioncontroller.h"
#include "llinventorymodel.h"
#include "llinventorymodelbackgroundfetch.h"
#include "llmeshrepository.h"
#include "llstartup.h"
#include "llviewerjointattachment.h"
#include "llviewercamera.h"
#include "llviewerobjectlist.h"
#include "llkeyboard.h"
#include "llselectmgr.h"
#include "llviewercontrol.h"
#include "llviewerregion.h"
#include "llworld.h"
#include "llanimationstates.h"
#include "llcircuit.h"
#include "pipeline.h"
#include "llviewertexture.h"
#include "llvoavatar.h"
#include "llvoavatarself.h"
#include "llvovolume.h"
#include "lldrawpool.h"
#include "llspatialpartition.h"
#include "llvertexbuffer.h"
#include "workqueue.h"
#include "llviewermediafocus.h"

namespace cf
{
    namespace
    {
        static_assert(sizeof(cf_object_vertex) == 32, "cf_object_vertex layout changed");
        static_assert(sizeof(cf_object_vertex_tangent) == 48, "cf_object_vertex_tangent layout changed");
        static_assert(sizeof(cf_geometry_face) == 16, "cf_geometry_face layout changed");
        static_assert(sizeof(cf_object_instance) == 136, "cf_object_instance layout changed");
        static_assert(sizeof(cf_batch_vertex) == 72, "cf_batch_vertex layout changed");
        static_assert(sizeof(cf_batch_range) == 16, "cf_batch_range layout changed");
        static_assert(sizeof(cf_batch_buffer) == 24, "cf_batch_buffer layout changed");
        static_assert(sizeof(cf_batch_group) == 40, "cf_batch_group layout changed");
        static_assert(sizeof(cf_batch_draw) == 544, "cf_batch_draw layout changed");
        static_assert(sizeof(cf_batch_glow) == 72, "cf_batch_glow layout changed");
        static_assert(sizeof(cf_batch_matrix) == 176, "cf_batch_matrix layout changed");
        static_assert(sizeof(cf_attachment) == 112, "cf_attachment layout changed");
        static_assert(sizeof(cf_batch_skins) == 8, "cf_batch_skins layout changed");
        static_assert(sizeof(cf_batch_skin) == 16, "cf_batch_skin layout changed");
        static_assert(sizeof(cf_batch_weights) == 24, "cf_batch_weights layout changed");
        static_assert(sizeof(cf_texture_transform) == 24, "cf_texture_transform layout changed");
        static_assert(sizeof(cf_object_face) == 240, "cf_object_face layout changed");
        static_assert(sizeof(cf_geometry) == 64, "cf_geometry layout changed");
        static_assert(sizeof(cf_vertex_weights) == 24, "cf_vertex_weights layout changed");
        static_assert(sizeof(cf_skin_joint) == 68, "cf_skin_joint layout changed");

        struct TextureEntryRenderMaterial : LLTextureEntry
        {
            static LLPointer<LLGLTFMaterial> LLTextureEntry::* member() { return &TextureEntryRenderMaterial::mGLTFRenderMaterial; }
        };

        const LLGLTFMaterial* renderMaterialOf(const LLTextureEntry* te)
        {
            const LLPointer<LLGLTFMaterial>& render = te->*TextureEntryRenderMaterial::member();
            return render.notNull() ? render.get() : te->getGLTFMaterial();
        }
        static_assert(sizeof(cf_attachment) == 112, "cf_attachment layout changed");
        static_assert(sizeof(cf_avatar) == 208, "cf_avatar layout changed");
        static_assert(sizeof(cf_avatar_appearance) == 200, "cf_avatar_appearance layout changed");
        static_assert(sizeof(cf_avatar_joint_pose) == 24, "cf_avatar_joint_pose layout changed");
        static_assert(sizeof(cf_animation) == 48, "cf_animation layout changed");
        static_assert(sizeof(cf_animation_track) == 16, "cf_animation_track layout changed");
        static_assert(sizeof(cf_rotation_key) == 20, "cf_rotation_key layout changed");
        static_assert(sizeof(cf_position_key) == 16, "cf_position_key layout changed");
        static_assert(sizeof(cf_avatar_motions) == 16, "cf_avatar_motions layout changed");
        static_assert(sizeof(cf_avatar_motion) == 32, "cf_avatar_motion layout changed");
        static_assert(sizeof(cf_occlusion_query) == 32, "cf_occlusion_query layout changed");
        static_assert(sizeof(cf_occlusion_result) == 8, "cf_occlusion_result layout changed");
        static_assert(sizeof(cf_avatar_joint_change) == 28, "cf_avatar_joint_change layout changed");
        static_assert(sizeof(cf_avatar_morph_change) == 12, "cf_avatar_morph_change layout changed");

        constexpr S32 MAX_FACES = 45;
        constexpr S32 BAKE_COUNT = CF_BAKE_COUNT;
        constexpr U8  BAKE_TE[BAKE_COUNT] = { 8, 9, 10, 11, 19, 20, 40, 41, 42, 43, 44 };
        constexpr S32 AVATAR_HOVER_PARAM = 11001;
        constexpr F64 APPEARANCE_POLL_SECONDS = 0.25;

        constexpr F32 SHINY_LEVEL[4] = { 0.f, 0.25f, 0.5f, 0.75f };

        constexpr U8 BUMP_CODE_LIMIT = 18;
        const char* const STANDARD_BUMP[BUMP_CODE_LIMIT - 3] = {
            "058c75c0-a0d5-f2f8-43f3-e9699a89c2fc",
            "6c9fa78a-1c69-2168-325b-3e03ffa348ce",
            "b8eed5f0-64b7-6e12-b67f-43fa8e773440",
            "9deab416-9c63-78d6-d558-9a156f12044c",   // checker
            "db9d39ec-a896-c287-1ced-64566217021e",   // concrete
            "f2d7b6f6-4200-1e9a-fd5b-96459e950f94",
            "d9258671-868f-7511-c321-7baef9e948a4",
            "d21e44ca-ff1c-a96e-b2ef-c0753426b7d9",
            "4726f13e-bd07-f2fb-feb0-bfa2ac58ab61",
            "e569711a-27c2-aad4-9246-0c910239a179",
            "073c9723-540c-5449-cdd4-0e87fdc159e3",
            "ae874d1a-93ef-54fb-5fd3-eb0cb156afc0",
            "92e66e00-f56f-598a-7997-048aa64cde18",
            "83b77fc6-10b4-63ec-4de7-f40629f238c5",
            "735198cf-6ea0-2550-e222-21d3c6a341ae",
        };

        LLUUID bumpSource(U8 code, const LLUUID& diffuse)
        {
            if (code == 1 || code == 2)
            {
                return diffuse;
            }
            if (code >= 3 && code < BUMP_CODE_LIMIT)
            {
                return LLUUID(STANDARD_BUMP[code - 3]);
            }
            return LLUUID::null;
        }

        F32 normalMapScale()
        {
            static LLCachedControl<F32> scale(gSavedSettings, "RenderNormalMapScale", 64.f);
            return scale();
        }

        constexpr F32 AUTO_MASK_CUTOFF = 0.33f;
        constexpr F32 BLEND_DISCARD = 0.004f;
        constexpr F32 MASK_BIAS = 0.001953125f;

        bool isHudPoint(S32 point)
        {
            return point >= 31 && point <= 38;
        }

        U64 batchKey(const void* p)
        {
            return static_cast<U64>(reinterpret_cast<uintptr_t>(p));
        }

        S32 bakeOnMeshIndex(const LLUUID& id)
        {
            static const LLUUID* const BAKES[BAKE_COUNT] =
            {
                &IMG_USE_BAKED_HEAD, &IMG_USE_BAKED_UPPER, &IMG_USE_BAKED_LOWER, &IMG_USE_BAKED_EYES,
                &IMG_USE_BAKED_SKIRT, &IMG_USE_BAKED_HAIR, &IMG_USE_BAKED_LEFTARM, &IMG_USE_BAKED_LEFTLEG,
                &IMG_USE_BAKED_AUX1, &IMG_USE_BAKED_AUX2, &IMG_USE_BAKED_AUX3,
            };
            for (S32 i = 0; i < BAKE_COUNT; ++i)
            {
                if (id == *BAKES[i])
                {
                    return i;
                }
            }
            return -1;
        }

        S32 resolveBakeOnMesh(LLVOAvatar* avatar, bool hud, LLUUID& id, U8& url_te, bool& hidden)
        {
            const S32 bake = bakeOnMeshIndex(id);
            if (bake < 0)
            {
                return -1;
            }
            const U8 bake_te = BAKE_TE[bake];
            const LLTextureEntry* avatar_te = avatar ? avatar->getTE(bake_te) : nullptr;
            const LLUUID bake_id = avatar_te ? avatar_te->getID() : LLUUID::null;
            if (bake_id == IMG_INVISIBLE)
            {
                hidden = true;
                id.setNull();
            }
            else if (bake_id.notNull() && bake_id != IMG_DEFAULT_AVATAR && bake_id != IMG_DEFAULT && !hud)
            {
                id = bake_id;
                url_te = bake_te;
            }
            else
            {
                id.setNull();
            }
            return bake;
        }

        bool isInvisiprim(const LLUUID& id)
        {
            return id == IMG_ALPHA_GRAD || id == IMG_ALPHA_GRAD_2D;
        }

        F32 srgbToLinear(F32 c)
        {
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }

        void toUnityMatrix(const LLMatrix4& m, float (&out)[16])
        {
            static const S32 p[4] = { 0, 2, 1, 3 };
            for (S32 i = 0; i < 4; ++i)
            {
                for (S32 j = 0; j < 4; ++j)
                {
                    out[j * 4 + i] = m.mMatrix[p[j]][p[i]];
                }
            }
        }

        void setTransform(cf_texture_transform& out, F32 rotation, F32 mag_s, F32 mag_t, F32 off_s, F32 off_t)
        {
            const F32 cos_ang = std::cos(rotation);
            const F32 sin_ang = std::sin(rotation);
            out.m[0] = cos_ang * mag_s;
            out.m[1] = sin_ang * mag_s;
            out.m[2] = -sin_ang * mag_t;
            out.m[3] = cos_ang * mag_t;
            out.offset[0] = off_s + 0.5f;
            out.offset[1] = off_t + 0.5f;
        }

        void setPbrTransform(cf_texture_transform& out, const LLGLTFMaterial::TextureTransform& tt)
        {
            const F32 c = std::cos(tt.mRotation);
            const F32 s = std::sin(tt.mRotation);
            auto apply = [&](F32 u, F32 v, F32& ou, F32& ov)
            {
                const F32 x = u * tt.mScale.mV[VX];
                const F32 y = (1.f - v) * tt.mScale.mV[VY];
                const F32 rx = c * x + s * y + tt.mOffset.mV[VX];
                const F32 ry = -s * x + c * y + tt.mOffset.mV[VY];
                ou = rx;
                ov = 1.f - ry;
            };
            F32 u0, v0, uu, vu, uv, vv;
            apply(0.f, 0.f, u0, v0);
            apply(1.f, 0.f, uu, vu);
            apply(0.f, 1.f, uv, vv);
            out.m[0] = uu - u0;
            out.m[1] = uv - u0;
            out.m[2] = vu - v0;
            out.m[3] = vv - v0;
            out.offset[0] = u0 + 0.5f * (out.m[0] + out.m[1]);
            out.offset[1] = v0 + 0.5f * (out.m[2] + out.m[3]);
        }

        void setPbrNormalRotation(F32 (&out)[3], const LLGLTFMaterial::TextureTransform& tt)
        {
            auto sign = [](F32 v) { return v > 0.f ? 1.f : (v < 0.f ? -1.f : 0.f); };
            const F32 khr_rotation = -tt.mRotation;
            F32 wx = std::cos(khr_rotation);
            F32 wy = -std::sin(khr_rotation);
            const F32 sx = sign(tt.mScale.mV[VX]);
            const F32 sy = sign(tt.mScale.mV[VY]);
            wx *= sx;
            wy *= sy;
            wx += 1.f - std::fabs(sign(sign(wx) + 0.5f * sign(wy)));
            const F32 length = std::sqrt(wx * wx + wy * wy);
            if (length > 0.f)
            {
                wx /= length;
                wy /= length;
            }
            wy = -wy;
            out[0] = wx;
            out[1] = wy;
            out[2] = sx * sy;
        }

        void planarProjection(F32& s, F32& t, const F32* n, const F32* vec)
        {
            F32 b[3];
            const F32 d = n[0];
            if (d >= 0.5f || d <= -0.5f)
            {
                b[0] = 0.f; b[1] = d < 0.f ? -1.f : 1.f; b[2] = 0.f;
            }
            else
            {
                b[0] = n[1] > 0.f ? -1.f : 1.f; b[1] = 0.f; b[2] = 0.f;
            }
            const F32 tangent[3] = { b[1] * n[2] - b[2] * n[1], b[2] * n[0] - b[0] * n[2], b[0] * n[1] - b[1] * n[0] };
            const F32 tv = tangent[0] * vec[0] + tangent[1] * vec[1] + tangent[2] * vec[2];
            const F32 bv = b[0] * vec[0] + b[1] * vec[1] + b[2] * vec[2];
            t = -(tv * 2.f - 0.5f);
            s = 1.f + (bv * 2.f - 0.5f);
        }

        LLVector3 toUnity(const LLVector3& v)
        {
            return LLVector3(v.mV[VX], v.mV[VZ], v.mV[VY]);
        }

        LLQuaternion toUnity(const LLQuaternion& q)
        {
            return LLQuaternion(-q.mQ[VX], -q.mQ[VZ], -q.mQ[VY], q.mQ[VW]);
        }

        LLVector3 angularToUnity(const LLVector3& w)
        {
            return LLVector3(-w.mV[VX], -w.mV[VZ], -w.mV[VY]);
        }

        LLVector3 turnRate(const LLQuaternion& from, const LLQuaternion& to, F64 dt)
        {
            if (!(dt > 0.0) || dt > 0.25)
            {
                return LLVector3::zero;
            }
            const F32 ax = to.mQ[VX], ay = to.mQ[VY], az = to.mQ[VZ], aw = to.mQ[VW];
            const F32 bx = -from.mQ[VX], by = -from.mQ[VY], bz = -from.mQ[VZ], bw = from.mQ[VW];
            F32 w = aw * bw - ax * bx - ay * by - az * bz;
            F32 x = aw * bx + ax * bw + ay * bz - az * by;
            F32 y = aw * by - ax * bz + ay * bw + az * bx;
            F32 z = aw * bz + ax * by - ay * bx + az * bw;
            if (w < 0.f)
            {
                w = -w; x = -x; y = -y; z = -z;
            }
            const F32 s = sqrtf(x * x + y * y + z * z);
            if (s < 1e-7f)
            {
                return LLVector3::zero;
            }
            const F32 rate = 2.f * atan2f(s, w) / (F32)dt;
            return LLVector3(x / s * rate, y / s * rate, z / s * rate);
        }

        struct ViewerObjectStatic : LLViewerObject
        {
            static bool LLViewerObject::* member() { return &ViewerObjectStatic::mStatic; }
        };

        struct ViewerObjectSpin : LLViewerObject
        {
            static LLQuaternion LLViewerObject::* member() { return &ViewerObjectSpin::mAngularVelocityRot; }
        };

        bool nearlyEqual(const LLVector3& a, const LLVector3& b, F32 epsilon)
        {
            return (a - b).magVecSquared() <= epsilon * epsilon;
        }

        bool nearlyEqual(const LLQuaternion& a, const LLQuaternion& b)
        {
            const F32 dot = a.mQ[VX] * b.mQ[VX] + a.mQ[VY] * b.mQ[VY] + a.mQ[VZ] * b.mQ[VZ] + a.mQ[VW] * b.mQ[VW];
            return fabsf(dot) >= 1.f - 1e-7f;
        }

        void interpolationTerms(LLViewerObject* object, LLVector3& velocity, LLVector3& acceleration,
                                LLVector3& angular_velocity)
        {
            velocity.setZero();
            acceleration.setZero();
            angular_velocity.setZero();
            static LLCachedControl<bool> velocity_interpolate(gSavedSettings, "VelocityInterpolate");
            if (!object || object->isDead() || object->*ViewerObjectStatic::member() || !velocity_interpolate
                || object->isSelected())
            {
                return;
            }
            const F32 dilation = object->getRegion() ? object->getRegion()->getTimeDilation() : 1.f;
            angular_velocity = angularToUnity(object->getAngularVelocity()) * dilation;
            if (object->isAttachment())
            {
                return;
            }
            velocity = toUnity(object->getVelocity()) * dilation;
            acceleration = toUnity(object->getAcceleration()) * (dilation * dilation);
        }

        void put(float (&out)[3], const LLVector3& v)
        {
            out[0] = v.mV[0];
            out[1] = v.mV[1];
            out[2] = v.mV[2];
        }

        void buildMatrices(const LLVector3& t, const LLQuaternion& q, const LLVector3& s,
                           F32 object_to_world[12], F32 world_to_object[12])
        {
            const F32 x = q.mQ[VX], y = q.mQ[VY], z = q.mQ[VZ], w = q.mQ[VW];
            const F32 r[3][3] =
            {
                { 1.f - 2.f * (y * y + z * z), 2.f * (x * y - w * z),       2.f * (x * z + w * y) },
                { 2.f * (x * y + w * z),       1.f - 2.f * (x * x + z * z), 2.f * (y * z - w * x) },
                { 2.f * (x * z - w * y),       2.f * (y * z + w * x),       1.f - 2.f * (x * x + y * y) },
            };
            const F32 scale[3] = { s.mV[0], s.mV[1], s.mV[2] };

            for (S32 j = 0; j < 3; ++j)
            {
                for (S32 i = 0; i < 3; ++i)
                {
                    object_to_world[j * 3 + i] = r[i][j] * scale[j];
                }
            }
            object_to_world[9] = t.mV[0];
            object_to_world[10] = t.mV[1];
            object_to_world[11] = t.mV[2];

            F32 inv[3][3];
            for (S32 i = 0; i < 3; ++i)
            {
                const F32 si = std::fabs(scale[i]) > 1e-6f ? scale[i] : 1e-6f;
                for (S32 j = 0; j < 3; ++j)
                {
                    inv[i][j] = r[j][i] / si;
                }
            }
            for (S32 j = 0; j < 3; ++j)
            {
                for (S32 i = 0; i < 3; ++i)
                {
                    world_to_object[j * 3 + i] = inv[i][j];
                }
            }
            for (S32 i = 0; i < 3; ++i)
            {
                world_to_object[9 + i] = -(inv[i][0] * t.mV[0] + inv[i][1] * t.mV[1] + inv[i][2] * t.mV[2]);
            }
        }

        template <typename T>
        void appendBytes(std::vector<U8>& out, const T* data, size_t count)
        {
            const U8* bytes = reinterpret_cast<const U8*>(data);
            out.insert(out.end(), bytes, bytes + sizeof(T) * count);
        }

        U64 floatBits(F32 value)
        {
            U32 bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

        void worldTransform(LLDrawable* drawable, LLVector3& position, LLQuaternion& rotation)
        {
            LLDrawable* parent = drawable->getParent();
            LLViewerObject* object = drawable->getVObj();
            if (!parent || !object)
            {
                position = drawable->mXform.getPosition();
                rotation = drawable->mXform.getRotation();
                return;
            }
            LLVector3 parent_position;
            LLQuaternion parent_rotation;
            worldTransform(parent, parent_position, parent_rotation);
            position = parent_position + object->getPosition() * parent_rotation;
            rotation = object->getRotation() * parent_rotation;
        }

        LLViewerObject* attachmentRoot(LLViewerObject* object)
        {
            LLViewerObject* root = object;
            while (root && root->getParent() && !((LLViewerObject*)root->getParent())->isAvatar())
            {
                root = (LLViewerObject*)root->getParent();
            }
            return root;
        }

        std::string volumeType(LLVOVolume* volume)
        {
            if (!volume)
            {
                return "not a volume";
            }
            if (volume->isMesh())
            {
                return volume->isRiggedMesh() ? "rigged mesh" : "mesh";
            }
            if (volume->isSculpted())
            {
                return "sculpt";
            }
            return "prim";
        }
    }


    struct RenderEmitter::Item
    {
        LLDrawable*         drawable = nullptr;
        U32                 objectId = 0;
        bool                isAvatar = false;
        bool                geometryReady = false;
        bool                geometryEmitted = false;
        bool                dirty = false;
        bool                shown = false;
        bool                attached = false;
        bool                hiddenAttachment = false;
        U64                 geometryKey = 0;
        S32                 lod = -1;
        U32                 bakeMask = 0;
        std::vector<LLUUID> textures;
        std::vector<LLUUID> linearTextures;
        std::vector<U8>     lastRecord;
        F64                 turnClock = -1.0;
        LLQuaternion        turnRotation;
        LLVector3           turnRate;
        std::string         status;

        std::vector<LLUUID> bakes;
        std::vector<U8>     appearance;
        std::string         nameTag;
        bool                appearanceDirty = true;
        std::vector<LLUUID> bakeTEs;

        struct Volume
        {
            S32       index = -1;
            LLJoint*  joint = nullptr;
            LLVector3 position;
            LLVector3 scale;
        };
        struct Morph
        {
            LLVisualParam* param = nullptr;
            F32            weight = 0.f;
        };
        bool                            dynamicsReady = false;
        bool                            paramsOwned = false;
        std::vector<Volume>             volumes;
        std::vector<std::vector<Morph>> morphs;
        std::vector<U8>                 lastMotions;
    };

    struct RenderEmitter::ShapeKey
    {
        const LLVolume*       volume = nullptr;
        U64                   signature = 0;
        const LLMeshSkinInfo* skin = nullptr;
        bool operator<(const ShapeKey& other) const
        {
            if (volume != other.volume) return volume < other.volume;
            if (signature != other.signature) return signature < other.signature;
            return skin < other.skin;
        }
    };

    struct RenderEmitter::Shape
    {
        ShapeKey                       id;
        U64                            serial = 0;
        LLPointer<LLVolume>            volume;
        LLConstPointer<LLMeshSkinInfo> skin;
        S32                            refs = 0;
        LLVector3                      boundsMin;
        LLVector3                      boundsMax;
    };

    struct RenderEmitter::Geometry
    {
        U64              key = 0;
        std::vector<U64> id;
        Shape*           shape = nullptr;
        std::vector<F32> mapping;
        bool             tangents = false;
        S32              refs = 0;
        bool             sent = false;
    };

    struct RenderEmitter::Skin
    {
        U64                            key = 0;
        LLConstPointer<LLMeshSkinInfo> info;
        std::vector<S32>               joints;
        LLMatrix4                      bindShape;
        bool                           sent = false;
    };

    struct RenderEmitter::Outputs
    {
        std::vector<U8> instances;
        S32             instanceCount = 0;
        std::vector<U8> attachments;
        S32             attachmentCount = 0;
        std::vector<U8> avatars;
        std::vector<std::vector<U8>> appearances;
    };

    RenderEmitter::RenderEmitter() = default;
    RenderEmitter::~RenderEmitter() = default;

    void RenderEmitter::init(textures::Fetcher* fetcher, const Appearance* definitions, const std::string& data_dir)
    {
        mFetcher = fetcher;
        mDefinitions = definitions;
        mDataDir = data_dir;
        mAnimation.setDefinitions(definitions);
    }


    RenderEmitter::Item* RenderEmitter::find(LLDrawable* drawable)
    {
        auto it = mItems.find(drawable);
        return it == mItems.end() ? nullptr : it->second.get();
    }

    RenderEmitter::Item& RenderEmitter::itemFor(LLDrawable* drawable)
    {
        auto& slot = mItems[drawable];
        if (!slot)
        {
            slot = std::make_unique<Item>();
            slot->drawable = drawable;
            slot->isAvatar = drawable->isAvatar();
        }
        return *slot;
    }

    void RenderEmitter::markDirty(LLDrawable* drawable, bool with_children)
    {
        if (!drawable || drawable->isDead())
        {
            return;
        }
        LLViewerObject* object = drawable->getVObj();
        if (!object || (!object->isAvatar() && !drawable->getVOVolume()))
        {
            return;
        }
        Item& item = itemFor(drawable);
        if (!item.dirty)
        {
            item.dirty = true;
            mDirty.push_back(drawable);
        }
        if (with_children)
        {
            for (LLViewerObject* child : object->getChildren())
            {
                if (child && child->mDrawable.notNull())
                {
                    markDirty(child->mDrawable, false);
                }
            }
        }
    }

    void RenderEmitter::markLinksetDirty(LLViewerObject* object)
    {
        if (object && object->mDrawable.notNull())
        {
            markDirty(object->mDrawable, true);
        }
    }

    void RenderEmitter::waitFor(const LLUUID& texture_id, LLDrawable* drawable)
    {
        auto& waiters = mWaitingTextures[texture_id];
        if (std::find(waiters.begin(), waiters.end(), drawable) == waiters.end())
        {
            waiters.push_back(drawable);
        }
    }

    void RenderEmitter::onTextureReady(const LLUUID& texture_id, bool alpha_changed)
    {
        auto batched = alpha_changed ? mBatchTextureGroups.find(texture_id) : mBatchTextureGroups.end();
        if (batched != mBatchTextureGroups.end())
        {
            for (LLSpatialGroup* group : batched->second)
            {
                if (group && !group->isDead())
                {
                    group->dirtyGeom();
                    gPipeline.markRebuild(group);
                }
            }
        }

        auto it = mWaitingTextures.find(texture_id);
        if (it == mWaitingTextures.end())
        {
            return;
        }
        std::vector<LLDrawable*> waiters;
        waiters.swap(it->second);
        mWaitingTextures.erase(it);
        for (LLDrawable* drawable : waiters)
        {
            if (find(drawable))
            {
                markDirty(drawable, false);
            }
        }
    }

    void RenderEmitter::releaseTextures(Item& item)
    {
        if (mFetcher)
        {
            for (const LLUUID& id : item.textures)
            {
                mFetcher->release(id);
            }
            for (const LLUUID& id : item.linearTextures)
            {
                mFetcher->releaseLinear(id);
            }
        }
        item.textures.clear();
        item.linearTextures.clear();
    }

    void RenderEmitter::releaseBakes(Item& item)
    {
        if (mFetcher)
        {
            for (const LLUUID& id : item.bakes)
            {
                mFetcher->release(id);
            }
        }
        item.bakes.clear();
    }

    void RenderEmitter::hide(Item& item)
    {
        if (item.shown)
        {
            (item.isAvatar ? mRemovedAvatars : item.attached ? mRemovedAttachments : mRemovedObjects).push_back(item.objectId);
            item.shown = false;
            item.appearance.clear();
            item.nameTag.clear();
            item.appearanceDirty = true;
            item.lastMotions.clear();
            item.dynamicsReady = false;
            item.volumes.clear();
            item.morphs.clear();
        }
        item.lastRecord.clear();
        if (item.geometryKey != 0)
        {
            releaseGeometry(item.geometryKey);
            item.geometryKey = 0;
        }
        item.geometryEmitted = false;
        releaseTextures(item);
        releaseBakes(item);
    }


    void RenderEmitter::onDrawableCreated(LLDrawable* drawable)
    {
        markDirty(drawable, false);
    }

    void RenderEmitter::onDrawableGeometry(LLDrawable* drawable)
    {
        if (!drawable || drawable->isDead() || !drawable->getVOVolume())
        {
            return;
        }
        itemFor(drawable).geometryReady = true;
        markDirty(drawable, false);
    }

    void RenderEmitter::onDrawableMoved(LLDrawable* drawable)
    {
        markDirty(drawable, drawable && !drawable->isAvatar());
    }

    void RenderEmitter::onDrawableActiveChanged(LLDrawable* drawable)
    {
        markDirty(drawable, false);
    }

    void RenderEmitter::onDrawableTextured(LLDrawable* drawable)
    {
        markDirty(drawable, false);
    }

    void RenderEmitter::onDrawableRemoved(LLDrawable* drawable)
    {
        auto it = mItems.find(drawable);
        if (it == mItems.end())
        {
            return;
        }
        hide(*it->second);
        mItems.erase(it);
    }

    void RenderEmitter::onAvatarSkeleton(LLVOAvatar* avatar)
    {
        if (avatar && avatar->mDrawable.notNull())
        {
            if (Item* item = find(avatar->mDrawable))
            {
                item->appearanceDirty = true;
            }
        }
        mAnimation.onSkeletonChanged(avatar);
    }

    void RenderEmitter::onJointOverridesChanged(LLVOAvatar* avatar)
    {
        onAvatarSkeleton(avatar);
    }

    void RenderEmitter::onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset)
    {
        mAnimation.onMotionCommand(avatar, id, op, start_offset);
    }

    void RenderEmitter::onMotionsFlush(LLVOAvatar* avatar)
    {
        mAnimation.onMotionsFlush(avatar);
    }

    void RenderEmitter::onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal)
    {
        mAnimation.onGroundUnderPelvis(avatar, ground, normal);
    }

    bool RenderEmitter::ownsVisualParams(const LLCharacter* character)
    {
        return mAnimation.ownsVisualParams(character);
    }

    void RenderEmitter::onAttached(LLVOAvatar* avatar, LLViewerObject* object, LLViewerJointAttachment* attachment_point,
                                   LLJoint* parent_joint, const LLVector3& local_pos, const LLQuaternion& local_rot)
    {
        markLinksetDirty(object);
    }

    void RenderEmitter::onDetached(LLViewerObject* object, LLViewerJointAttachment* attachment_point)
    {
        markLinksetDirty(object);
    }

    void RenderEmitter::onAttachmentVisibility(LLViewerObject* object, LLViewerJointAttachment* attachment_point, bool visible)
    {
        if (!object)
        {
            return;
        }
        LLVOAvatar* avatar = object->getAvatarAncestor();
        const bool hidden = !visible && avatar && avatar->isVisible();
        std::vector<LLViewerObject*> linkset{ object };
        for (LLViewerObject* child : object->getChildren())
        {
            linkset.push_back(child);
        }
        for (LLViewerObject* prim : linkset)
        {
            if (prim && prim->mDrawable.notNull() && !prim->isAvatar())
            {
                Item& item = itemFor(prim->mDrawable);
                if (item.hiddenAttachment != hidden)
                {
                    item.hiddenAttachment = hidden;
                    markDirty(prim->mDrawable, false);
                }
            }
        }
    }


    const RenderEmitter::Skin* RenderEmitter::skinFor(const LLMeshSkinInfo* info)
    {
        if (!info)
        {
            return nullptr;
        }
        auto& slot = mSkins[info];
        if (!slot)
        {
            slot = std::make_unique<Skin>();
            slot->key = mNextSkinKey++;
            slot->info = info;
            skeleton::load(mDataDir);
            for (const std::string& name : info->mJointNames)
            {
                const S32 joint = skeleton::find(name);
                slot->joints.push_back(joint >= 0 ? joint : 0);
            }
            slot->bindShape = LLMatrix4(info->mBindShapeMatrix.getF32ptr());
        }
        return slot.get();
    }

    void RenderEmitter::sendSkin(const Skin* skin)
    {
        if (!skin || skin->sent)
        {
            return;
        }
        Event event;
        event.type = CF_EVENT_SKIN;
        cf_skin header{};
        header.key = skin->key;
        header.joint_count = static_cast<S32>(skin->joints.size());
        appendBytes(event.data, &header, 1);
        const LLMeshSkinInfo& info = *skin->info;
        for (size_t j = 0; j < skin->joints.size(); ++j)
        {
            cf_skin_joint joint{};
            joint.joint = skin->joints[j];
            const LLMatrix4 inverse_bind = j < info.mInvBindMatrix.size()
                ? LLMatrix4(info.mInvBindMatrix[j].getF32ptr()) : LLMatrix4();
            toUnityMatrix(inverse_bind, joint.inverse_bind);
            appendBytes(event.data, &joint, 1);
        }
        events().push(std::move(event));
        const_cast<Skin*>(skin)->sent = true;
    }

    RenderEmitter::Geometry* RenderEmitter::acquireGeometry(LLVolume* volume, const LLMeshSkinInfo* skin,
                                                            const std::vector<F32>& mapping, bool tangents)
    {
        const S32 face_count = volume->getNumVolumeFaces();
        U64 signature = 1469598103934665603ULL;
        auto mix = [&signature](U64 value)
        {
            signature ^= value;
            signature *= 1099511628211ULL;
        };
        mix(static_cast<U64>(face_count));
        mix(static_cast<U64>(static_cast<U32>(volume->getSculptLevel())));
        for (S32 f = 0; f < face_count; ++f)
        {
            const LLVolumeFace& face = volume->getVolumeFace(f);
            mix(static_cast<U64>(face.mNumVertices));
            mix(static_cast<U64>(face.mNumIndices));
        }
        if (volume->getParams().isSculpt() && !volume->getParams().isMeshSculpt() && face_count > 0)
        {
            const LLVolumeFace& face = volume->getVolumeFace(0);
            for (S32 v = 0; v < face.mNumVertices; v += 7)
            {
                const F32* p = face.mPositions[v].getF32ptr();
                mix(floatBits(p[0]));
                mix(floatBits(p[1]));
                mix(floatBits(p[2]));
            }
        }

        ShapeKey key;
        key.volume = volume;
        key.signature = signature;
        key.skin = skin;
        auto& shape_slot = mShapes[key];
        if (!shape_slot)
        {
            shape_slot = std::make_unique<Shape>();
            Shape& shape = *shape_slot;
            shape.id = key;
            shape.serial = mNextShapeId++;
            shape.volume = volume;
            shape.skin = skin;
            LLVector3 lo(1e9f, 1e9f, 1e9f);
            LLVector3 hi(-1e9f, -1e9f, -1e9f);
            for (S32 f = 0; f < face_count; ++f)
            {
                const LLVolumeFace& face = volume->getVolumeFace(f);
                for (S32 v = 0; v < face.mNumVertices; ++v)
                {
                    const F32* p = face.mPositions[v].getF32ptr();
                    const LLVector3 u(p[0], p[2], p[1]);
                    lo.set(llmin(lo.mV[0], u.mV[0]), llmin(lo.mV[1], u.mV[1]), llmin(lo.mV[2], u.mV[2]));
                    hi.set(llmax(hi.mV[0], u.mV[0]), llmax(hi.mV[1], u.mV[1]), llmax(hi.mV[2], u.mV[2]));
                }
            }
            if (lo.mV[0] > hi.mV[0])
            {
                lo.set(-0.5f, -0.5f, -0.5f);
                hi.set(0.5f, 0.5f, 0.5f);
            }
            shape.boundsMin = lo;
            shape.boundsMax = hi;
        }
        Shape* shape = shape_slot.get();

        std::vector<U64> id;
        id.reserve(mapping.size() + 2);
        id.push_back(shape->serial);
        id.push_back(tangents ? 1 : 0);
        for (F32 m : mapping)
        {
            id.push_back(floatBits(m));
        }
        auto& slot = mGeometries[id];
        if (!slot)
        {
            slot = std::make_unique<Geometry>();
            slot->key = mNextGeometryKey++;
            slot->id = id;
            slot->shape = shape;
            slot->mapping = mapping;
            slot->tangents = tangents;
            ++shape->refs;
            mGeometryByKey[slot->key] = slot.get();
        }
        ++slot->refs;
        return slot.get();
    }

    void RenderEmitter::releaseGeometry(U64 key)
    {
        auto it = mGeometryByKey.find(key);
        if (it == mGeometryByKey.end())
        {
            return;
        }
        Geometry* geometry = it->second;
        if (--geometry->refs > 0)
        {
            return;
        }
        if (geometry->sent)
        {
            mReleasedGeometry.push_back(key);
        }
        Shape* shape = geometry->shape;
        mGeometryByKey.erase(it);
        mGeometries.erase(geometry->id);
        if (shape && --shape->refs <= 0)
        {
            mShapes.erase(shape->id);
        }
    }

    void RenderEmitter::emitGeometry(const Geometry& geometry)
    {
        LLVolume& volume = *geometry.shape->volume;
        const S32 face_count = std::min<S32>(volume.getNumVolumeFaces(), MAX_FACES);
        S32 vertex_count = 0;
        S32 index_count = 0;
        for (S32 f = 0; f < face_count; ++f)
        {
            vertex_count += volume.getVolumeFace(f).mNumVertices;
            index_count += volume.getVolumeFace(f).mNumIndices;
        }
        const Skin* skin = skinFor(geometry.shape->skin.get());
        sendSkin(skin);
        LLMatrix3 normal_matrix;
        LLMatrix3 bind_rotation;
        if (skin)
        {
            LLMatrix4 inverse = skin->bindShape;
            inverse.invert();
            inverse.transpose();
            normal_matrix = inverse.getMat3();
            bind_rotation = skin->bindShape.getMat3();
        }

        const bool with_tangents = geometry.tangents;
        Event event;
        event.type = CF_EVENT_GEOMETRY;
        const size_t vertex_stride = with_tangents ? sizeof(cf_object_vertex_tangent) : sizeof(cf_object_vertex);
        event.data.resize(sizeof(cf_geometry) + sizeof(cf_geometry_face) * face_count
                          + vertex_stride * vertex_count + sizeof(U32) * index_count
                          + (skin ? sizeof(cf_vertex_weights) * vertex_count : 0));
        auto* header = reinterpret_cast<cf_geometry*>(event.data.data());
        auto* faces = reinterpret_cast<cf_geometry_face*>(header + 1);
        U8* vertex_region = reinterpret_cast<U8*>(faces + face_count);
        auto* indices = reinterpret_cast<U32*>(vertex_region + vertex_stride * vertex_count);
        auto* weights = skin ? reinterpret_cast<cf_vertex_weights*>(indices + index_count) : nullptr;
        std::vector<cf_object_vertex> plain(static_cast<size_t>(vertex_count));
        std::vector<F32> tangent_data(with_tangents ? static_cast<size_t>(vertex_count) * 4 : 0);
        cf_object_vertex* vertices = plain.data();
        F32* tangents = with_tangents ? tangent_data.data() : nullptr;
        header->flags = (skin ? CF_GEOMETRY_RIGGED : 0u) | (with_tangents ? CF_GEOMETRY_TANGENTS : 0u);
        header->skin_key = skin ? skin->key : 0;

        header->key = geometry.key;
        header->lod = LLVolumeLODGroup::getVolumeDetailFromScale(volume.getDetail());
        header->face_count = face_count;
        header->vertex_count = vertex_count;
        header->index_count = index_count;
        for (S32 k = 0; k < 3; ++k)
        {
            header->bounds_min[k] = geometry.shape->boundsMin.mV[k];
            header->bounds_max[k] = geometry.shape->boundsMax.mV[k];
        }

        const std::vector<F32>& mapping = geometry.mapping;
        const size_t planar_scale = static_cast<size_t>(face_count);
        const bool has_scale = mapping.size() >= planar_scale + 3;
        const F32 scale[3] = { has_scale ? mapping[planar_scale] : 1.f,
                               has_scale ? mapping[planar_scale + 1] : 1.f,
                               has_scale ? mapping[planar_scale + 2] : 1.f };

        S32 vbase = 0;
        S32 ibase = 0;
        for (S32 f = 0; f < face_count; ++f)
        {
            const LLVolumeFace& face = volume.getVolumeFace(f);
            faces[f].vertex_offset = vbase;
            faces[f].vertex_count = face.mNumVertices;
            faces[f].index_offset = ibase;
            faces[f].index_count = face.mNumIndices;

            const bool planar = static_cast<size_t>(f) < mapping.size() && mapping[f] != 0.f;
            if (with_tangents)
            {
                volume.genTangents(f);
            }

            for (S32 v = 0; v < face.mNumVertices; ++v)
            {
                const F32* p = face.mPositions[v].getF32ptr();
                const F32* n = face.mNormals[v].getF32ptr();
                cf_object_vertex& out = vertices[vbase + v];
                if (skin)
                {
                    const LLVector3 bp = LLVector3(p[0], p[1], p[2]) * skin->bindShape;
                    LLVector3 bn = LLVector3(n[0], n[1], n[2]) * normal_matrix;
                    bn.normalize();
                    out.px = bp.mV[0]; out.py = bp.mV[2]; out.pz = bp.mV[1];
                    out.nx = bn.mV[0]; out.ny = bn.mV[2]; out.nz = bn.mV[1];

                    cf_vertex_weights& w = weights[vbase + v];
                    const S32 joints = static_cast<S32>(skin->joints.size());
                    F32 total = 0.f;
                    if (face.mWeights)
                    {
                        const F32* wv = face.mWeights[v].getF32ptr();
                        for (S32 k = 0; k < 4; ++k)
                        {
                            S32 joint = static_cast<S32>(wv[k]);
                            const F32 weight = wv[k] - static_cast<F32>(joint);
                            if (joint < 0 || joint >= joints)
                            {
                                joint = 0;
                            }
                            w.joints[k] = static_cast<U16>(joint);
                            w.weights[k] = weight > 0.f ? weight : 0.f;
                            total += w.weights[k];
                        }
                    }
                    if (total > 0.f)
                    {
                        for (F32& weight : w.weights)
                        {
                            weight /= total;
                        }
                    }
                    else
                    {
                        w.joints[0] = 0;
                        w.weights[0] = 1.f;
                    }
                }
                else
                {
                    out.px = p[0]; out.py = p[2]; out.pz = p[1];
                    out.nx = n[0]; out.ny = n[2]; out.nz = n[1];
                }
                F32 s = face.mTexCoords ? face.mTexCoords[v].mV[0] : 0.f;
                F32 t = face.mTexCoords ? face.mTexCoords[v].mV[1] : 0.f;
                if (planar)
                {
                    const F32 vec[3] = { p[0] * scale[0], p[1] * scale[1], p[2] * scale[2] };
                    planarProjection(s, t, n, vec);
                }
                out.u = s;
                out.v = t;
                if (tangents)
                {
                    F32* tangent = tangents + static_cast<size_t>(vbase + v) * 4;
                    const F32* tv = face.mTangents ? face.mTangents[v].getF32ptr() : nullptr;
                    LLVector3 t3 = tv ? LLVector3(tv[0], tv[1], tv[2]) : LLVector3(1.f, 0.f, 0.f);
                    if (skin)
                    {
                        t3 = t3 * bind_rotation;
                    }
                    t3.normalize();
                    tangent[0] = t3.mV[0];
                    tangent[1] = t3.mV[2];
                    tangent[2] = t3.mV[1];
                    tangent[3] = tv ? -tv[3] : -1.f;
                }
            }
            for (S32 k = 0; k + 2 < face.mNumIndices; k += 3)
            {
                indices[ibase + k] = static_cast<U32>(vbase + face.mIndices[k]);
                indices[ibase + k + 1] = static_cast<U32>(vbase + face.mIndices[k + 2]);
                indices[ibase + k + 2] = static_cast<U32>(vbase + face.mIndices[k + 1]);
            }
            vbase += face.mNumVertices;
            ibase += face.mNumIndices;
        }
        if (with_tangents)
        {
            auto* out = reinterpret_cast<cf_object_vertex_tangent*>(vertex_region);
            for (S32 v = 0; v < vertex_count; ++v)
            {
                const cf_object_vertex& in = plain[v];
                const F32* t = tangents + static_cast<size_t>(v) * 4;
                out[v] = { in.px, in.py, in.pz, in.nx, in.ny, in.nz, t[0], t[1], t[2], t[3], in.u, in.v };
            }
        }
        else if (!plain.empty())
        {
            std::memcpy(vertex_region, plain.data(), sizeof(cf_object_vertex) * plain.size());
        }
        events().push(std::move(event));
    }


    void RenderEmitter::refreshVolume(Item& item, Outputs& out)
    {
        LLDrawable* drawable = item.drawable;
        LLVOVolume* vobj = drawable->getVOVolume();
        if (!vobj || vobj->isDead())
        {
            item.status = "dead";
            hide(item);
            return;
        }
        if (!item.geometryReady)
        {
            item.status = "waiting for its first rebuild (mesh asset / skin info / orphaned)";
            return;
        }
        LLVolume* volume = vobj->getVolume();
        if (!volume || volume->getNumVolumeFaces() == 0)
        {
            item.status = "volume has no faces";
            hide(item);
            return;
        }

        LLVOAvatar* avatar = vobj->getAvatarAncestor();
        Item* avatar_item = nullptr;
        LLViewerObject* root = vobj;
        const bool attached = avatar != nullptr && !avatar->isControlAvatar();
        if (attached)
        {
            root = attachmentRoot(vobj);
            avatar_item = avatar->mDrawable.notNull() ? find(avatar->mDrawable) : nullptr;
            if (!avatar_item || !avatar_item->shown)
            {
                item.status = "waiting for its avatar to be shown";
                hide(item);
                return;
            }
        }
        if (item.shown && item.attached != attached)
        {
            hide(item);
        }
        if (attached && item.hiddenAttachment && isHudPoint(ATTACHMENT_ID_FROM_STATE(root->getAttachmentState())))
        {
            item.status = "hidden (attachment visibility)";
            hide(item);
            return;
        }
        if (!attached)
        {
            item.status = "drawn batched (spatial group)";
            hide(item);
            return;
        }
        const S32 point = attached ? ATTACHMENT_ID_FROM_STATE(root->getAttachmentState()) : 0;
        const bool hud = attached && isHudPoint(point);
        if (attached && !hud)
        {
            refreshBatchedAttachment(item, out, vobj, root, *avatar_item, point);
            return;
        }

        const LLMeshSkinInfo* skin_info = attached && drawable->isState(LLDrawable::RIGGED) && !vobj->isAnimatedObject()
            ? vobj->getSkinInfo() : nullptr;
        const bool rigged = skin_info != nullptr;

        const S32 face_count = std::min<S32>(volume->getNumVolumeFaces(), MAX_FACES);

        std::vector<F32> mapping;
        mapping.reserve(static_cast<size_t>(face_count) + 3);
        bool any_planar = false;
        bool tangents = false;
        for (S32 f = 0; f < face_count; ++f)
        {
            const LLTextureEntry* te = vobj->getTE(static_cast<U8>(f));
            bool planar = false;
            if (te)
            {
                planar = te->getTexGen() == LLTextureEntry::TEX_GEN_PLANAR;
                const LLMaterialPtr& material = te->getMaterialParams();
                tangents = tangents || (material.notNull() && material->getNormalID().notNull());
                const LLGLTFMaterial* pbr = renderMaterialOf(te);
                tangents = tangents
                    || (pbr && pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL].notNull());
            }
            any_planar = any_planar || planar;
            mapping.push_back(planar ? 1.f : 0.f);
        }
        const LLVector3 object_scale = vobj->getScale();
        if (any_planar)
        {
            mapping.insert(mapping.end(), { object_scale.mV[0], object_scale.mV[1], object_scale.mV[2] });
        }

        Geometry* geometry = acquireGeometry(volume, skin_info, mapping, tangents);
        if (item.geometryKey != 0)
        {
            releaseGeometry(item.geometryKey);
        }
        item.geometryKey = geometry->key;
        if (!geometry->sent)
        {
            emitGeometry(*geometry);
            geometry->sent = true;
        }
        item.geometryEmitted = true;
        item.lod = vobj->getLOD();
        if (item.objectId == 0)
        {
            assignObjectId(item);
        }
        item.shown = true;
        item.attached = attached;

        std::vector<std::pair<LLUUID, std::string>> textures;
        std::vector<LLUUID> linear_textures;
        std::vector<cf_object_face> faces(face_count);
        U32 bake_mask = 0;
        for (S32 f = 0; f < face_count; ++f)
        {
            const LLTextureEntry* te = vobj->getTE(static_cast<U8>(f));
            cf_object_face& face = faces[f];
            if (!te)
            {
                face.color[0] = face.color[1] = face.color[2] = face.color[3] = 1.f;
                continue;
            }
            LLUUID texture = te->getID();
            std::string bake_url;
            bool bake_hidden = false;
            if (attached)
            {
                U8 url_te = 0;
                const S32 bake = resolveBakeOnMesh(avatar, hud, texture, url_te, bake_hidden);
                if (bake >= 0)
                {
                    bake_mask |= 1u << bake;
                }
                if (url_te)
                {
                    bake_url = avatar->getImageURL(url_te, texture);
                }
            }
            bool media_face = false;
            if (vobj->mDrawable.notNull() && f < vobj->mDrawable->getNumFaces())
            {
                const LLFace* facep = vobj->mDrawable->getFace(f);
                const LLViewerTexture* face_tex = facep ? facep->getTexture() : nullptr;
                if (facep && facep->hasMedia() && face_tex && face_tex->getType() == LLViewerTexture::MEDIA_TEXTURE)
                {
                    media_face = true;
                    texture = face_tex->getID();
                    bake_url.clear();
                    bake_hidden = false;
                }
            }
            std::memcpy(face.texture, texture.mData, sizeof(face.texture));
            const LLColor4& color = te->getColor();
            face.color[0] = srgbToLinear(color.mV[VRED]);
            face.color[1] = srgbToLinear(color.mV[VGREEN]);
            face.color[2] = srgbToLinear(color.mV[VBLUE]);
            face.color[3] = color.mV[VALPHA];
            face.glow = te->getGlow();

            if (const LLGLTFMaterial* pbr = renderMaterialOf(te))
            {
                face.flags = CF_FACE_PBR | (pbr->mDoubleSided ? static_cast<U32>(CF_FACE_DOUBLE_SIDED) : 0u);
                face.color[0] = pbr->mBaseColor.mV[VRED];
                face.color[1] = pbr->mBaseColor.mV[VGREEN];
                face.color[2] = pbr->mBaseColor.mV[VBLUE];
                face.color[3] = pbr->mBaseColor.mV[VALPHA];
                LLUUID base_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR];
                const LLUUID& normal_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL];
                const LLUUID& orm_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_METALLIC_ROUGHNESS];
                LLUUID emissive_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE];
                std::string base_url;
                std::string emissive_url;
                if (attached)
                {
                    U8 base_te = 0;
                    U8 emissive_te = 0;
                    const S32 base_bake = resolveBakeOnMesh(avatar, hud, base_id, base_te, bake_hidden);
                    const S32 emissive_bake = resolveBakeOnMesh(avatar, hud, emissive_id, emissive_te, bake_hidden);
                    bake_mask |= (base_bake >= 0 ? 1u << base_bake : 0u) | (emissive_bake >= 0 ? 1u << emissive_bake : 0u);
                    if (base_te)
                    {
                        base_url = avatar->getImageURL(base_te, base_id);
                    }
                    if (emissive_te)
                    {
                        emissive_url = avatar->getImageURL(emissive_te, emissive_id);
                    }
                }
                if (media_face)
                {
                    base_id = texture;
                    base_url.clear();
                }
                std::memcpy(face.texture, base_id.mData, sizeof(face.texture));
                std::memcpy(face.normal_map, normal_id.mData, sizeof(face.normal_map));
                std::memcpy(face.specular_map, orm_id.mData, sizeof(face.specular_map));
                std::memcpy(face.emissive_map, emissive_id.mData, sizeof(face.emissive_map));
                if (base_id.notNull() && !media_face)
                {
                    textures.emplace_back(base_id, base_url);
                }
                if (emissive_id.notNull())
                {
                    textures.emplace_back(emissive_id, emissive_url);
                }
                if (normal_id.notNull())
                {
                    linear_textures.push_back(normal_id);
                }
                if (orm_id.notNull())
                {
                    linear_textures.push_back(orm_id);
                }
                setPbrTransform(face.transforms[0], pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR]);
                setPbrTransform(face.transforms[1], pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL]);
                setPbrTransform(face.transforms[2], pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_METALLIC_ROUGHNESS]);
                setPbrTransform(face.emissive_transform, pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE]);
                setPbrNormalRotation(face.normal_rotation, pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL]);
                face.emissive[0] = pbr->mEmissiveColor.mV[VRED];
                face.emissive[1] = pbr->mEmissiveColor.mV[VGREEN];
                face.emissive[2] = pbr->mEmissiveColor.mV[VBLUE];
                face.metallic = pbr->mMetallicFactor;
                face.roughness = pbr->mRoughnessFactor;
                if (pbr->mAlphaMode == LLGLTFMaterial::ALPHA_MODE_BLEND)
                {
                    face.flags |= pbr->mBaseColor.mV[VALPHA] == 0.f ? CF_FACE_HIDDEN : CF_FACE_ALPHA_BLEND;
                    face.alpha_cutoff = 0.f;
                }
                else if (pbr->mAlphaMode == LLGLTFMaterial::ALPHA_MODE_MASK)
                {
                    face.flags |= CF_FACE_ALPHA_MASK;
                    face.alpha_cutoff = pbr->mAlphaCutoff;
                }
                continue;
            }

            if (te->getFullbright())
            {
                face.flags |= CF_FACE_FULLBRIGHT;
            }

            {
                F32 ms = 1.f, mt = 1.f, os = 0.f, ot = 0.f;
                te->getScale(&ms, &mt);
                te->getOffset(&os, &ot);
                setTransform(face.transforms[0], te->getRotation(), ms, mt, os, ot);
                face.transforms[1] = face.transforms[0];
                face.transforms[2] = face.transforms[0];
            }

            const LLMaterialPtr& material = te->getMaterialParams();
            const U8 alpha_mode = material.notNull() ? material->getDiffuseAlphaMode()
                                                     : static_cast<U8>(LLMaterial::DIFFUSE_ALPHA_MODE_BLEND);
            const bool use_material = material.notNull()
                && !(material->isEmpty() && alpha_mode == LLMaterial::DIFFUSE_ALPHA_MODE_BLEND);

            const F32 face_alpha = color.mV[VALPHA];
            const bool color_alpha = face_alpha < 0.999f;
            bool hidden = face_alpha <= 0.f || bake_hidden || (!color_alpha && isInvisiprim(texture));
            bool alpha = color_alpha;
            bool texture_mask = false;
            if (!hidden && texture.notNull() && !media_face)
            {
                textures.emplace_back(texture, bake_url);
                S32 texture_alpha = 0;
                if (mFetcher && mFetcher->alphaFlags(texture, texture_alpha))
                {
                    if (texture_alpha & cf::textures::TEXTURE_ALPHA_CHANNEL)
                    {
                        alpha = true;
                        texture_mask = (texture_alpha & CF_TEXTURE_ALPHA_MASK) != 0;
                    }
                }
                else
                {
                    waitFor(texture, drawable);
                }
            }
            if (alpha && material.notNull())
            {
                alpha = alpha_mode == LLMaterial::DIFFUSE_ALPHA_MODE_BLEND || color_alpha;
            }
            const bool mask = alpha && texture_mask && !rigged && face_alpha == 1.f && face.glow == 0.f
                && !(material.notNull() && alpha_mode == LLMaterial::DIFFUSE_ALPHA_MODE_BLEND)
                && !hud;

            const U8 bump_code = te->getBumpmap();
            const bool bumped = !hidden && !alpha && !te->getFullbright() && bake_url.empty() && !media_face
                && bump_code > 0 && bump_code < BUMP_CODE_LIMIT
                && (material.isNull() || material->getNormalID().isNull());
            const LLUUID bump_id = bumped && mFetcher
                ? mFetcher->bumpMap(bumpSource(bump_code, texture), bump_code, normalMapScale()) : LLUUID::null;

            bool shaded = !hidden && !mask && (!alpha || use_material);
            if (hidden)
            {
                face.flags |= CF_FACE_HIDDEN;
            }
            else if (mask)
            {
                face.flags |= CF_FACE_ALPHA_MASK;
                face.alpha_cutoff = AUTO_MASK_CUTOFF;
            }
            else if (alpha)
            {
                face.flags |= CF_FACE_ALPHA_BLEND;
                face.alpha_cutoff = BLEND_DISCARD;
            }
            else if (use_material && !bumped && alpha_mode == LLMaterial::DIFFUSE_ALPHA_MODE_MASK)
            {
                face.flags |= CF_FACE_ALPHA_MASK;
                face.alpha_cutoff = std::max(0.f, material->getAlphaMaskCutoff() / 255.f - MASK_BIAS);
            }
            else if (use_material && !bumped && alpha_mode == LLMaterial::DIFFUSE_ALPHA_MODE_EMISSIVE)
            {
                face.flags |= CF_FACE_EMISSIVE_MASK;
            }
            if (shaded)
            {
                const F32 shiny = SHINY_LEVEL[te->getShiny() & 3];
                F32 spec[3] = { shiny, shiny, shiny };
                F32 gloss = shiny;
                F32 env = shiny;
                if (bump_id.notNull())
                {
                    std::memcpy(face.normal_map, bump_id.mData, sizeof(face.normal_map));
                    linear_textures.push_back(bump_id);
                }
                if (use_material && !bumped)
                {
                    const LLUUID& specular_id = material->getSpecularID();
                    if (specular_id.notNull())
                    {
                        const LLColor4U color_u = material->getSpecularLightColor();
                        for (S32 k = 0; k < 3; ++k)
                        {
                            spec[k] = color_u.mV[k] / 255.f;
                        }
                        gloss = material->getSpecularLightExponent() / 255.f;
                        env = material->getEnvironmentIntensity() / 255.f;
                        std::memcpy(face.specular_map, specular_id.mData, sizeof(face.specular_map));
                        textures.emplace_back(specular_id, std::string());
                        F32 ms, mt, os, ot;
                        material->getSpecularRepeat(ms, mt);
                        material->getSpecularOffset(os, ot);
                        setTransform(face.transforms[2], material->getSpecularRotation(), ms, mt, os, ot);
                    }
                    const LLUUID& normal_id = material->getNormalID();
                    if (normal_id.notNull())
                    {
                        std::memcpy(face.normal_map, normal_id.mData, sizeof(face.normal_map));
                        linear_textures.push_back(normal_id);
                        F32 ms, mt, os, ot;
                        material->getNormalRepeat(ms, mt);
                        material->getNormalOffset(os, ot);
                        setTransform(face.transforms[1], material->getNormalRotation(), ms, mt, os, ot);
                    }
                }
                for (S32 k = 0; k < 3; ++k)
                {
                    face.specular[k] = srgbToLinear(spec[k]);
                }
                face.specular[3] = env;
                face.glossiness = gloss;
            }
        }
        {
            const LLVector3 center = attached ? avatar->getPositionAgent() : drawable->getPositionAgent();
            const F32 pixel_area = LLPipeline::calcPixelArea(center, object_scale, *LLViewerCamera::getInstance());
            for (const auto& texture : textures)
            {
                LLViewerTextureManager::getFetchedTexture(texture.first)->addTextureStats(pixel_area);
            }
            for (const LLUUID& id : linear_textures)
            {
                const LLUUID source = mFetcher ? mFetcher->bumpSourceOf(id) : id;
                LLViewerTextureManager::getFetchedTexture(source)->addTextureStats(pixel_area);
            }
        }

        std::vector<LLUUID> held;
        std::vector<LLUUID> held_linear;
        if (mFetcher)
        {
            for (const auto& texture : textures)
            {
                if (texture.second.empty())
                {
                    mFetcher->acquire(texture.first);
                }
                else
                {
                    mFetcher->acquire(texture.first, texture.second);
                }
                held.push_back(texture.first);
            }
            for (const LLUUID& id : linear_textures)
            {
                mFetcher->acquireLinear(id);
                held_linear.push_back(id);
            }
        }
        releaseTextures(item);
        item.textures = std::move(held);
        item.linearTextures = std::move(held_linear);
        item.bakeMask = bake_mask;

        Shape* shape = geometry->shape;
        const LLVector3 unity_scale = toUnity(drawable->getScale());
        if (attached)
        {
            LLVector3 position = root->getPosition();
            LLQuaternion rotation = root->getRotation();
            if (root != vobj)
            {
                position = position + vobj->getPosition() * rotation;
                rotation = vobj->getRotation() * rotation;
            }
            const LLVector3 unity_position = toUnity(position);
            const LLQuaternion unity_rotation = toUnity(rotation);

            cf_attachment record{};
            record.object_id = item.objectId;
            record.avatar_id = avatar_item->objectId;
            record.point = point;
            record.flags = (rigged ? static_cast<U32>(CF_ATTACHMENT_RIGGED) : 0u)
                         | (hud ? static_cast<U32>(CF_ATTACHMENT_HUD) : 0u);
            record.geometry_key = geometry->key;
            record.face_count = face_count;
            record.bake_mask = bake_mask;
            for (S32 k = 0; k < 3; ++k)
            {
                record.position[k] = unity_position.mV[k];
                record.scale[k] = unity_scale.mV[k];
            }
            for (S32 k = 0; k < 4; ++k)
            {
                record.rotation[k] = unity_rotation.mQ[k];
            }
            std::vector<U8> bytes;
            appendBytes(bytes, &record, 1);
            appendBytes(bytes, faces.data(), faces.size());
            item.status = "shown as attachment";
            if (bytes != item.lastRecord)
            {
                out.attachments.insert(out.attachments.end(), bytes.begin(), bytes.end());
                ++out.attachmentCount;
                item.lastRecord.swap(bytes);
            }
            return;
        }

        LLVector3 position;
        LLQuaternion rotation;
        worldTransform(drawable, position, rotation);
        const LLVector3 unity_position = toUnity(position);
        const LLQuaternion unity_rotation = toUnity(rotation);

        cf_object_instance instance{};
        instance.object_id = item.objectId;
        instance.face_count = face_count;
        instance.geometry_key = geometry->key;
        buildMatrices(unity_position, unity_rotation, unity_scale, instance.object_to_world, instance.world_to_object);
        const LLVector3 center = (shape->boundsMin + shape->boundsMax) * 0.5f;
        const LLVector3 extent = shape->boundsMax - shape->boundsMin;
        const F32* m = instance.object_to_world;
        for (S32 k = 0; k < 3; ++k)
        {
            instance.bounds_center[k] = m[k] * center.mV[0] + m[3 + k] * center.mV[1] + m[6 + k] * center.mV[2] + m[9 + k];
        }
        const LLVector3 scaled_extent(extent.mV[0] * unity_scale.mV[0], extent.mV[1] * unity_scale.mV[1],
                                      extent.mV[2] * unity_scale.mV[2]);
        instance.bounds_radius = 0.5f * scaled_extent.length();
        instance.flags = drawable->isActive() ? static_cast<U32>(CF_OBJECT_ACTIVE) : 0u;
        std::vector<U8> bytes;
        appendBytes(bytes, &instance, 1);
        appendBytes(bytes, faces.data(), faces.size());
        item.status = "shown in-world";
        if (bytes != item.lastRecord)
        {
            out.instances.insert(out.instances.end(), bytes.begin(), bytes.end());
            ++out.instanceCount;
            item.lastRecord.swap(bytes);
        }
    }

    void RenderEmitter::refreshBatchedAttachment(Item& item, Outputs& out, LLVOVolume* vobj, LLViewerObject* root,
                                                 const Item& avatar_item, S32 point)
    {
        LLDrawable* drawable = item.drawable;
        if (item.shown && !item.attached)
        {
            hide(item);
        }
        if (item.geometryKey != 0)
        {
            releaseGeometry(item.geometryKey);
            item.geometryKey = 0;
        }
        releaseTextures(item);
        item.geometryEmitted = true;
        if (item.objectId == 0)
        {
            assignObjectId(item);
        }
        item.shown = true;
        item.attached = true;

        U32 bake_mask = 0;
        const S32 te_count = std::min<S32>(vobj->getNumTEs(), MAX_FACES);
        for (S32 f = 0; f < te_count; ++f)
        {
            const LLTextureEntry* te = vobj->getTE(static_cast<U8>(f));
            const S32 bake = te ? bakeOnMeshIndex(te->getID()) : -1;
            if (bake >= 0)
            {
                bake_mask |= 1u << bake;
            }
        }
        item.bakeMask = bake_mask;

        LLVector3 position = root->getPosition();
        LLQuaternion rotation = root->getRotation();
        const LLVector3 frame_position = toUnity(position);
        const LLQuaternion frame_rotation = toUnity(rotation);
        if (root != vobj)
        {
            position = position + vobj->getPosition() * rotation;
            rotation = vobj->getRotation() * rotation;
        }
        const LLVector3 unity_position = toUnity(position);
        const LLQuaternion unity_rotation = toUnity(rotation);
        const LLVector3 unity_scale = toUnity(drawable->getScale());

        cf_attachment record{};
        record.object_id = item.objectId;
        record.avatar_id = avatar_item.objectId;
        record.point = point;
        record.flags = static_cast<U32>(CF_ATTACHMENT_BATCHED)
                     | (drawable->isState(LLDrawable::RIGGED) ? static_cast<U32>(CF_ATTACHMENT_RIGGED) : 0u)
                     | (item.hiddenAttachment ? static_cast<U32>(CF_ATTACHMENT_HIDDEN) : 0u);
        record.bake_mask = bake_mask;
        record.frame_key = batchKey(&drawable->getRenderMatrix());
        for (S32 k = 0; k < 3; ++k)
        {
            record.position[k] = unity_position.mV[k];
            record.scale[k] = unity_scale.mV[k];
            record.frame_position[k] = frame_position.mV[k];
        }
        for (S32 k = 0; k < 4; ++k)
        {
            record.rotation[k] = unity_rotation.mQ[k];
            record.frame_rotation[k] = frame_rotation.mQ[k];
        }
        std::vector<U8> bytes;
        appendBytes(bytes, &record, 1);
        item.status = item.hiddenAttachment ? "worn, batched (hidden)" : "worn, batched";
        if (bytes != item.lastRecord)
        {
            out.attachments.insert(out.attachments.end(), bytes.begin(), bytes.end());
            ++out.attachmentCount;
            item.lastRecord.swap(bytes);
        }
    }

    void RenderEmitter::refreshAvatar(Item& item, std::vector<U8>& avatars)
    {
        LLViewerObject* object = item.drawable->getVObj();
        LLVOAvatar* avatar = object ? object->asAvatar() : nullptr;
        if (!avatar || avatar->isDead() || (avatar->mIsDummy && !avatar->isControlAvatar()))
        {
            item.status = "not shown";
            hide(item);
            return;
        }
        LLControlAvatar* control = avatar->isControlAvatar() ? static_cast<LLControlAvatar*>(avatar) : nullptr;
        LLVOVolume* control_root = control ? control->mRootVolp : nullptr;
        LLVOAvatar* wearer = nullptr;
        if (control)
        {
            if (!control_root || control_root->isDead() || control_root->mDrawable.isNull()
                || control_root->mDrawable->isDead())
            {
                item.status = "control avatar without its volume";
                hide(item);
                return;
            }
            if (control_root->isHUDAttachment())
            {
                item.status = "control avatar of a HUD object (not drawn)";
                hide(item);
                return;
            }
            if (control_root->isAttachment())
            {
                wearer = control->getAttachedAvatar();
                Item* wearer_item = wearer && wearer->mDrawable.notNull() ? find(wearer->mDrawable) : nullptr;
                if (!wearer_item || !wearer_item->shown)
                {
                    item.status = "control avatar waiting for its wearer to be shown";
                    hide(item);
                    return;
                }
            }
        }
        if (item.objectId == 0)
        {
            assignObjectId(item);
        }
        if (!item.shown)
        {
            item.shown = true;
            item.appearanceDirty = true;
            for (const auto& point : avatar->mAttachmentPoints)
            {
                if (!point.second)
                {
                    continue;
                }
                for (const auto& attached : point.second->mAttachedObjects)
                {
                    markLinksetDirty(attached.get());
                }
            }
        }

        cf_avatar record{};
        record.avatar_id = item.objectId;
        std::memcpy(record.uuid, avatar->getID().mData, sizeof(record.uuid));
        if (avatar->isSelf())
        {
            record.flags |= CF_AVATAR_SELF;
        }
        LLVector3 velocity, acceleration, angular_velocity;
        interpolationTerms(avatar, velocity, acceleration, angular_velocity);
        LLViewerObject* seat = (LLViewerObject*)avatar->getParent();
        if (seat)
        {
            record.flags |= CF_AVATAR_SITTING;
            velocity.setZero();
            acceleration.setZero();
            if (seat->mDrawable.notNull())
            {
                if (Item* seat_item = find(seat->mDrawable))
                {
                    if (seat_item->shown)
                    {
                        record.seat_object_id = seat_item->objectId;
                    }
                }
                if (seat->mDrawable->isActive())
                {
                    record.seat_frame_key = batchKey(&seat->mDrawable->getRenderMatrix());
                }
            }
        }
        LLVector3 position;
        LLQuaternion rotation;
        LLJoint* root = avatar->getRootJoint();
        if (root && !root->getWorldPosition().isExactlyZero())
        {
            position = root->getWorldPosition();
            rotation = root->getWorldRotation();
        }
        else
        {
            worldTransform(item.drawable, position, rotation);
        }
        const LLVector3 p = toUnity(position);
        const LLQuaternion q = toUnity(rotation);
        if (mFrameClock != item.turnClock)
        {
            item.turnRate = item.turnClock >= 0.0 ? turnRate(item.turnRotation, q, mFrameClock - item.turnClock)
                                                  : LLVector3::zero;
            item.turnRotation = q;
            item.turnClock = mFrameClock;
        }
        angular_velocity = seat ? LLVector3::zero : item.turnRate;
        for (S32 k = 0; k < 3; ++k)
        {
            record.position[k] = p.mV[k];
            record.velocity[k] = velocity.mV[k];
            record.acceleration[k] = acceleration.mV[k];
            record.angular_velocity[k] = angular_velocity.mV[k];
        }
        for (S32 k = 0; k < 4; ++k)
        {
            record.rotation[k] = q.mQ[k];
        }
        if (control)
        {
            record.flags |= CF_AVATAR_CONTROL;
            LLDrawable* root_drawable = control_root->mDrawable;
            LLVector3 frame_position;
            LLQuaternion frame_rotation;
            LLViewerJointAttachment* attach = wearer ? wearer->getTargetAttachmentPoint(control_root) : nullptr;
            if (wearer && attach)
            {
                record.flags |= CF_AVATAR_CONTROL_WORN;
                const LLQuaternion joint_rotation = attach->getWorldRotation();
                frame_position = attach->getWorldPosition() + root_drawable->getPosition() * joint_rotation;
                frame_rotation = root_drawable->getRotation() * joint_rotation;
            }
            else
            {
                worldTransform(root_drawable, frame_position, frame_rotation);
            }
            const LLQuaternion inverse_frame = ~frame_rotation;
            const LLVector3 local_position = (position - frame_position) * inverse_frame;
            const LLQuaternion local_rotation = rotation * inverse_frame;
            record.frame_key = batchKey(&root_drawable->getRenderMatrix());
            put(record.frame_position, toUnity(local_position));
            const LLQuaternion lq = toUnity(local_rotation);
            for (S32 k = 0; k < 4; ++k)
            {
                record.frame_rotation[k] = lq.mQ[k];
            }
            std::vector<U8> bytes;
            appendBytes(bytes, &record, 1);
            item.status = wearer ? "shown (control avatar, worn)" : "shown (control avatar)";
            if (bytes != item.lastRecord)
            {
                avatars.insert(avatars.end(), bytes.begin(), bytes.end());
                item.lastRecord.swap(bytes);
            }
            return;
        }
        std::string name;
        if (LLNameValue* first = avatar->getNVPair("FirstName"))
        {
            name = first->getString();
        }
        if (LLNameValue* last = avatar->getNVPair("LastName"))
        {
            const std::string last_name = last->getString();
            if (!last_name.empty())
            {
                name += " " + last_name;
            }
        }
        std::strncpy(record.name, name.c_str(), sizeof(record.name) - 1);
        std::string name_tag = avatar->fsNameTagJson();
        if (name_tag != item.nameTag)
        {
            item.nameTag.swap(name_tag);
            events().push(CF_EVENT_AVATAR_NAME_TAG, (int32_t)item.objectId, std::string(), item.nameTag);
        }
        std::vector<U8> bytes;
        appendBytes(bytes, &record, 1);
        item.status = "shown";
        if (bytes != item.lastRecord)
        {
            avatars.insert(avatars.end(), bytes.begin(), bytes.end());
            item.lastRecord.swap(bytes);
        }
    }

    bool RenderEmitter::buildAppearance(LLVOAvatar* avatar, Item& item, std::vector<U8>& payload)
    {
        const std::vector<skeleton::Joint>* joints = skeleton::load(mDataDir);
        if (!joints || !mDefinitions || !avatar->isBuilt()
            || (!avatar->mFirstAppearanceMessageReceived && !avatar->isControlAvatar()))
        {
            return false;
        }
        const std::vector<std::vector<S32>>* morph_params = mDefinitions->morphParams();
        if (!morph_params)
        {
            return false;
        }

        cf_avatar_appearance header{};
        header.avatar_id = item.objectId;
        const ESex sex = avatar->getSex();
        header.flags = (sex == SEX_MALE ? static_cast<U32>(CF_APPEARANCE_MALE) : 0u);

        std::vector<LLUUID> bakes;
        std::vector<std::string> urls;
        std::vector<LLUUID> bake_tes(BAKE_COUNT);
        for (S32 b = 0; b < BAKE_COUNT; ++b)
        {
            const U8 te = BAKE_TE[b];
            const LLTextureEntry* entry = avatar->getTE(te);
            const LLUUID id = entry ? entry->getID() : LLUUID::null;
            bake_tes[b] = id;
            const bool defined = avatar->isTextureDefined((LLAvatarAppearanceDefines::ETextureIndex)te);
            const LLUUID bake = (defined && id != IMG_INVISIBLE) ? id : LLUUID::null;
            std::memcpy(header.bakes[b], bake.mData, 16);
            if (bake.notNull())
            {
                bakes.push_back(bake);
                urls.push_back(avatar->getImageURL(te, bake));
            }
            if (!avatar->isTextureVisible((LLAvatarAppearanceDefines::ETextureIndex)te))
            {
                header.flags |= 1u << (CF_APPEARANCE_HIDDEN_BAKES_SHIFT + b);
            }
            if (b == CF_BAKE_SKIRT && bake.notNull())
            {
                header.flags |= CF_APPEARANCE_SKIRT;
            }
        }

        F32 pelvis_fixup = 0.f;
        avatar->hasPelvisFixup(pelvis_fixup);
        header.hover = avatar->getHoverOffset().mV[VZ];
        header.root_offset = pelvis_fixup + avatar->getVisualParamWeight(AVATAR_HOVER_PARAM)
                           - (0.5f * avatar->mBodySize.mV[VZ] - avatar->getPelvisToFoot());
        header.joint_count = static_cast<S32>(joints->size());
        header.part_count = static_cast<S32>(morph_params->size());

        payload.clear();
        appendBytes(payload, &header, 1);
        for (const skeleton::Joint& definition : *joints)
        {
            cf_avatar_joint_pose pose{};
            LLJoint* joint = avatar->getJoint(definition.name);
            const LLVector3 position = joint ? joint->getPosition() : definition.position;
            const LLVector3 scale = joint ? joint->getScale() : definition.scale;
            put(pose.position, toUnity(position));
            put(pose.scale, toUnity(scale));
            appendBytes(payload, &pose, 1);
        }
        for (const std::vector<S32>& part : *morph_params)
        {
            const S32 count = static_cast<S32>(part.size());
            appendBytes(payload, &count, 1);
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
                appendBytes(payload, &weight, 1);
            }
        }

        if (bake_tes != item.bakeTEs)
        {
            item.bakeTEs = bake_tes;
            for (const auto& point : avatar->mAttachmentPoints)
            {
                if (point.second)
                {
                    for (const auto& attached : point.second->mAttachedObjects)
                    {
                        markLinksetDirty(attached.get());
                    }
                }
            }
        }

        if (mFetcher && bakes != item.bakes)
        {
            for (size_t i = 0; i < bakes.size(); ++i)
            {
                mFetcher->acquire(bakes[i], urls[i]);
            }
            releaseBakes(item);
            item.bakes = bakes;
        }
        return true;
    }



    U32 RenderEmitter::newOcclusionQuery()
    {
        U32 query = mNextOcclusionQuery++;
        if (query == 0)
        {
            query = mNextOcclusionQuery++;
        }
        return query;
    }

    void RenderEmitter::releaseOcclusionQuery(U32 query)
    {
        mOcclusionQueries.erase(query);
    }

    void RenderEmitter::issueOcclusionQuery(U32 query, const LLVector4a& center, const LLVector4a& half_size,
                                            bool depth_clamp)
    {
        OcclusionQuery& entry = mOcclusionQueries[query];
        entry.issuedFrame = mRendererFrame;
        entry.answered = false;
        entry.visible = true;

        cf_occlusion_query out{};
        out.id = query;
        out.flags = depth_clamp ? static_cast<U32>(CF_OCCLUSION_DEPTH_CLAMP) : 0u;
        put(out.center, toUnity(LLVector3(center.getF32ptr())));
        put(out.half_size, toUnity(LLVector3(half_size.getF32ptr())));
        appendBytes(mPendingOcclusionQueries, &out, 1);
        ++mPendingOcclusionCount;
    }

    bool RenderEmitter::occlusionResult(U32 query, bool& visible, U32& frames_waited)
    {
        auto found = mOcclusionQueries.find(query);
        if (found == mOcclusionQueries.end())
        {
            visible = true;
            frames_waited = 0;
            return true;
        }
        frames_waited = mRendererFrame - found->second.issuedFrame;
        visible = found->second.visible;
        return found->second.answered;
    }

    bool RenderEmitter::isOccludedByRenderer(LLDrawable* drawable)
    {
        if (mOccludedObjects.empty() || !drawable)
        {
            return false;
        }
        const Item* item = find(drawable);
        return item && item->objectId != 0 && mOccludedObjects.count(item->objectId) != 0;
    }

    void RenderEmitter::applyOcclusionResults(const std::vector<cf_occlusion_result>& results)
    {
        ++mRendererFrame;
        for (const cf_occlusion_result& result : results)
        {
            auto found = mOcclusionQueries.find(result.id);
            if (found != mOcclusionQueries.end())
            {
                found->second.answered = true;
                found->second.visible = result.visible != 0;
            }
        }
    }

    void RenderEmitter::setOccludedObjects(const std::vector<U32>& object_ids)
    {
        mOccludedObjects.clear();
        mOccludedObjects.insert(object_ids.begin(), object_ids.end());
    }


    bool RenderEmitter::prepareDynamics(LLVOAvatar* avatar, Item& item)
    {
        if (item.dynamicsReady)
        {
            return true;
        }
        const std::vector<skeleton::Joint>* joints = skeleton::load(mDataDir);
        const std::vector<std::vector<S32>>* morph_params = mDefinitions ? mDefinitions->morphParams() : nullptr;
        if (!joints || !morph_params)
        {
            return false;
        }
        item.volumes.clear();
        for (S32 j = 0; j < static_cast<S32>(joints->size()); ++j)
        {
            if (!(*joints)[j].bone)
            {
                if (LLJoint* joint = avatar->getJoint((*joints)[j].name))
                {
                    Item::Volume volume;
                    volume.index = j;
                    volume.joint = joint;
                    item.volumes.push_back(volume);
                }
            }
        }
        item.morphs.assign(morph_params->size(), {});
        for (size_t p = 0; p < morph_params->size(); ++p)
        {
            for (S32 param_id : (*morph_params)[p])
            {
                Item::Morph morph;
                morph.param = param_id != 0 ? avatar->getVisualParam(param_id) : nullptr;
                item.morphs[p].push_back(morph);
            }
        }
        item.dynamicsReady = true;
        return true;
    }

    namespace
    {
        F32 morphWeight(const LLVisualParam* param, ESex sex)
        {
            if (!param)
            {
                return 0.f;
            }
            return (param->getSex() & sex) ? param->getWeight() : param->getDefaultWeight();
        }

        constexpr F32 DYNAMICS_EPSILON = 1e-5f;

        bool differs(const LLVector3& a, const LLVector3& b)
        {
            return std::fabs(a.mV[0] - b.mV[0]) > DYNAMICS_EPSILON || std::fabs(a.mV[1] - b.mV[1]) > DYNAMICS_EPSILON
                || std::fabs(a.mV[2] - b.mV[2]) > DYNAMICS_EPSILON;
        }
    }

    void RenderEmitter::syncDynamics(LLVOAvatar* avatar, Item& item)
    {
        if (!prepareDynamics(avatar, item))
        {
            return;
        }
        for (Item::Volume& volume : item.volumes)
        {
            volume.position = toUnity(volume.joint->getPosition());
            volume.scale = toUnity(volume.joint->getScale());
        }
        const ESex sex = avatar->getSex();
        for (std::vector<Item::Morph>& part : item.morphs)
        {
            for (Item::Morph& morph : part)
            {
                morph.weight = morphWeight(morph.param, sex);
            }
        }
    }

    U32 RenderEmitter::animationKey(const LLUUID& id)
    {
        auto found = mAnimationKeys.find(id);
        if (found != mAnimationKeys.end())
        {
            return found->second;
        }
        const LLKeyframeMotion::JointMotionList* data = LLKeyframeDataCache::getKeyframeData(id);
        if (!data)
        {
            return 0;
        }

        Event event;
        event.type = CF_EVENT_ANIMATION;
        cf_animation header{};
        header.key = mNextAnimationKey++;
        std::memcpy(header.uuid, id.mData, 16);
        header.duration = data->mDuration;
        header.loop_in = data->mLoopInPoint;
        header.loop_out = data->mLoopOutPoint;
        header.ease_in = data->mEaseInDuration;
        header.ease_out = data->mEaseOutDuration;
        header.flags = data->mLoop ? static_cast<U32>(CF_ANIMATION_LOOP) : 0u;
        appendBytes(event.data, &header, 1);

        S32 track_count = 0;
        for (const LLKeyframeMotion::JointMotion* joint_motion : data->mJointMotionArray)
        {
            const S32 joint = joint_motion ? skeleton::find(joint_motion->mJointName) : -1;
            if (joint < 0)
            {
                continue;
            }
            const bool rotates = (joint_motion->mUsage & LLJointState::ROT) && !joint_motion->mRotationCurve.mKeys.empty();
            const bool moves = (joint_motion->mUsage & LLJointState::POS) && !joint_motion->mPositionCurve.mKeys.empty();
            if (!rotates && !moves)
            {
                continue;
            }
            cf_animation_track track{};
            track.joint = joint;
            track.priority = joint_motion->mPriority == LLJoint::USE_MOTION_PRIORITY
                ? static_cast<S32>(data->mBasePriority) : static_cast<S32>(joint_motion->mPriority);
            track.rotation_count = rotates ? static_cast<S32>(joint_motion->mRotationCurve.mKeys.size()) : 0;
            track.position_count = moves ? static_cast<S32>(joint_motion->mPositionCurve.mKeys.size()) : 0;
            appendBytes(event.data, &track, 1);
            if (rotates)
            {
                for (const auto& key : joint_motion->mRotationCurve.mKeys)
                {
                    cf_rotation_key out{};
                    out.time = key.second.mTime;
                    const LLQuaternion q = toUnity(key.second.mRotation);
                    out.rotation[0] = q.mQ[VX];
                    out.rotation[1] = q.mQ[VY];
                    out.rotation[2] = q.mQ[VZ];
                    out.rotation[3] = q.mQ[VW];
                    appendBytes(event.data, &out, 1);
                }
            }
            if (moves)
            {
                for (const auto& key : joint_motion->mPositionCurve.mKeys)
                {
                    cf_position_key out{};
                    out.time = key.second.mTime;
                    put(out.position, toUnity(key.second.mPosition));
                    appendBytes(event.data, &out, 1);
                }
            }
            ++track_count;
        }
        reinterpret_cast<cf_animation*>(event.data.data())->track_count = track_count;
        events().push(std::move(event));
        mAnimationKeys.emplace(id, header.key);
        return header.key;
    }

    bool RenderEmitter::buildMotions(LLVOAvatar* avatar, Item& item, std::vector<U8>& payload)
    {
        if (!prepareDynamics(avatar, item))
        {
            return false;
        }

        std::vector<U8> motions;
        S32 motion_count = 0;
        for (LLMotion* motion : avatar->getMotionController().getActiveMotions())
        {
            if (!motion)
            {
                continue;
            }
            const F32 weight = motion->getPose()->getWeight();
            if (!(weight > 0.f))
            {
                continue;
            }
            cf_avatar_motion out{};
            std::memcpy(out.uuid, motion->getID().mData, 16);
            out.weight = weight;
            out.flags = motion->getBlendType() == LLMotion::ADDITIVE_BLEND ? static_cast<U32>(CF_MOTION_ADDITIVE) : 0u;
            if (LLKeyframeMotion* keyframe = dynamic_cast<LLKeyframeMotion*>(motion))
            {
                out.time = keyframe->getLastUpdateTime();
                out.animation = animationKey(motion->getID());
            }
            appendBytes(motions, &out, 1);
            ++motion_count;
        }

        const Appearance::VisualParamTable* owned_table = mAnimation.paramTable();
        const bool owned = owned_table && mAnimation.ownsVisualParams(avatar);
        if (item.paramsOwned && !owned)
        {
            constexpr F32 UNSENT = 1e30f;
            for (Item::Volume& volume : item.volumes)
            {
                volume.position.set(UNSENT, UNSENT, UNSENT);
            }
            for (std::vector<Item::Morph>& part : item.morphs)
            {
                for (Item::Morph& morph : part)
                {
                    morph.weight = UNSENT;
                }
            }
        }
        item.paramsOwned = owned;
        auto ownedVolume = [&](const Item::Volume& volume)
        {
            return owned && volume.index >= 0
                && volume.index < static_cast<S32>(owned_table->ownedSkeletonJoints.size())
                && owned_table->ownedSkeletonJoints[volume.index];
        };
        auto ownedMorph = [&](size_t part, size_t morph)
        {
            return owned && part < owned_table->ownedMorphs.size() && morph < owned_table->ownedMorphs[part].size()
                && owned_table->ownedMorphs[part][morph];
        };

        std::vector<cf_avatar_joint_change> joints;
        for (Item::Volume& volume : item.volumes)
        {
            if (ownedVolume(volume))
            {
                continue;
            }
            const LLVector3 position = toUnity(volume.joint->getPosition());
            const LLVector3 scale = toUnity(volume.joint->getScale());
            if (differs(position, volume.position) || differs(scale, volume.scale))
            {
                volume.position = position;
                volume.scale = scale;
                cf_avatar_joint_change change{};
                change.joint = volume.index;
                put(change.position, position);
                put(change.scale, scale);
                joints.push_back(change);
            }
        }

        std::vector<cf_avatar_morph_change> morphs;
        const ESex sex = avatar->getSex();
        for (size_t p = 0; p < item.morphs.size(); ++p)
        {
            for (size_t m = 0; m < item.morphs[p].size(); ++m)
            {
                if (ownedMorph(p, m))
                {
                    continue;
                }
                Item::Morph& morph = item.morphs[p][m];
                const F32 weight = morphWeight(morph.param, sex);
                if (std::fabs(weight - morph.weight) > DYNAMICS_EPSILON)
                {
                    morph.weight = weight;
                    cf_avatar_morph_change change{};
                    change.part = static_cast<S32>(p);
                    change.morph = static_cast<S32>(m);
                    change.weight = weight;
                    morphs.push_back(change);
                }
            }
        }

        if (motions == item.lastMotions && joints.empty() && morphs.empty())
        {
            return false;
        }
        item.lastMotions = motions;

        cf_avatar_motions header{};
        header.avatar_id = item.objectId;
        header.motion_count = motion_count;
        header.joint_count = static_cast<S32>(joints.size());
        header.morph_count = static_cast<S32>(morphs.size());
        payload.clear();
        appendBytes(payload, &header, 1);
        payload.insert(payload.end(), motions.begin(), motions.end());
        if (!joints.empty())
        {
            appendBytes(payload, joints.data(), joints.size());
        }
        if (!morphs.empty())
        {
            appendBytes(payload, morphs.data(), morphs.size());
        }
        return true;
    }

    void RenderEmitter::onOriginShift(const LLVector3& shift, U64 agent_region, bool teleport)
    {
        if (!mOriginShiftPending)
        {
            mOriginShift = cf_origin_shift{};
            mOriginShiftPending = true;
        }
        mOriginShift.agent_region = agent_region;
        mOriginShift.shift[0] += shift.mV[VX];
        mOriginShift.shift[1] += shift.mV[VZ];
        mOriginShift.shift[2] += shift.mV[VY];
        mOriginShift.teleport = (mOriginShift.teleport || teleport) ? 1 : 0;

        for (auto& entry : mItems)
        {
            Item& item = *entry.second;
            if (!item.isAvatar && item.shown && !item.dirty)
            {
                item.dirty = true;
                mDirty.push_back(entry.first);
            }
        }
    }

    void RenderEmitter::refreshTextureStats()
    {
        LLViewerCamera& camera = *LLViewerCamera::getInstance();
        for (const auto& [drawable, item] : mItems)
        {
            if (!item->shown || item->isAvatar)
            {
                continue;
            }
            for (const LLUUID& id : item->textures)
            {
                LLViewerTextureManager::getFetchedTexture(id)->resetTextureStats();
            }
            for (const LLUUID& id : item->linearTextures)
            {
                LLViewerTextureManager::getFetchedTexture(id)->resetTextureStats();
            }
        }
        for (const auto& [drawable, item] : mItems)
        {
            if (!item->shown || item->isAvatar || !drawable || drawable->isDead() || !drawable->getVObj())
            {
                continue;
            }
            const F32 pixel_area = LLPipeline::calcPixelArea(drawable->getPositionAgent(),
                                                             drawable->getVObj()->getScale(), camera);
            for (const LLUUID& id : item->textures)
            {
                LLViewerTextureManager::getFetchedTexture(id)->addTextureStats(pixel_area);
            }
            for (const LLUUID& id : item->linearTextures)
            {
                LLViewerTextureManager::getFetchedTexture(id)->addTextureStats(pixel_area);
            }
        }
    }

    void RenderEmitter::assignObjectId(Item& item)
    {
        item.objectId = mNextObjectId++;
        const LLViewerObject* object = item.drawable ? item.drawable->getVObj().get() : nullptr;
        mNewObjectKeys.push_back(cf_object_key_entry{ item.objectId, 0u, cf::objectKey(object) });
    }

    void RenderEmitter::flush()
    {
        if (mOriginShiftPending)
        {
            Event event;
            event.type = CF_EVENT_ORIGIN_SHIFT;
            event.data.resize(sizeof(mOriginShift));
            std::memcpy(event.data.data(), &mOriginShift, sizeof(mOriginShift));
            events().push(std::move(event));
            mOriginShiftPending = false;
        }
        if (!mNewObjectKeys.empty())
        {
            Event keys;
            keys.type = CF_EVENT_OBJECT_KEYS;
            const S32 header[2] = { static_cast<S32>(mNewObjectKeys.size()), 0 };
            appendBytes(keys.data, header, 2);
            appendBytes(keys.data, mNewObjectKeys.data(), mNewObjectKeys.size());
            events().push(std::move(keys));
            mNewObjectKeys.clear();
        }
        if (mAnimation.busy())
        {
            mAnimation.holdVisualParams(shownAvatars());
        }

        Outputs out;
        for (auto& entry : mItems)
        {
            Item& item = *entry.second;
            if (item.isAvatar && item.shown && !item.dirty)
            {
                item.dirty = true;
                mDirty.push_back(entry.first);
            }
        }
        for (LLCharacter* character : LLCharacter::sInstances)
        {
            LLVOAvatar* avatar = static_cast<LLVOAvatar*>(character);
            if (!avatar->isControlAvatar() || avatar->isDead() || avatar->mDrawable.isNull() || avatar->mDrawable->isDead())
            {
                continue;
            }
            Item* item = find(avatar->mDrawable);
            if (!item || !item->shown)
            {
                markDirty(avatar->mDrawable, false);
            }
        }
        if (!mDirty.empty())
        {
            std::vector<LLDrawable*> dirty;
            dirty.swap(mDirty);
            for (int pass = 0; pass < 2; ++pass)
            {
                for (LLDrawable* drawable : dirty)
                {
                    Item* item = find(drawable);
                    if (!item || !item->dirty || item->isAvatar != (pass == 0))
                    {
                        continue;
                    }
                    item->dirty = false;
                    if (drawable->isDead())
                    {
                        hide(*item);
                        continue;
                    }
                    if (item->isAvatar)
                    {
                        refreshAvatar(*item, out.avatars);
                    }
                    else
                    {
                        refreshVolume(*item, out);
                    }
                }
                if (pass == 0 && !mDirty.empty())
                {
                    dirty.insert(dirty.end(), mDirty.begin(), mDirty.end());
                    mDirty.clear();
                }
            }
        }

        const F64 now = LLTimer::getTotalSeconds();
        const bool poll = now - mLastAppearancePoll >= APPEARANCE_POLL_SECONDS;
        if (poll)
        {
            mLastAppearancePoll = now;
        }
        for (auto& entry : mItems)
        {
            Item& item = *entry.second;
            if (!item.isAvatar || !item.shown || !(item.appearanceDirty || poll))
            {
                continue;
            }
            LLViewerObject* object = item.drawable->getVObj();
            LLVOAvatar* avatar = object ? object->asAvatar() : nullptr;
            if (!avatar || avatar->isDead())
            {
                continue;
            }
            std::vector<U8> payload;
            if (buildAppearance(avatar, item, payload))
            {
                syncDynamics(avatar, item);
                item.appearanceDirty = false;
                if (payload != item.appearance)
                {
                    item.appearance = payload;
                    out.appearances.push_back(std::move(payload));
                }
            }
        }

        if (out.instanceCount > 0)
        {
            Event event;
            event.type = CF_EVENT_OBJECTS_UPDATED;
            appendBytes(event.data, &out.instanceCount, 1);
            event.data.insert(event.data.end(), out.instances.begin(), out.instances.end());
            events().push(std::move(event));
        }
        if (!out.avatars.empty())
        {
            Event event;
            event.type = CF_EVENT_AVATARS_UPDATED;
            const S32 count = static_cast<S32>(out.avatars.size() / sizeof(cf_avatar));
            appendBytes(event.data, &count, 1);
            event.data.insert(event.data.end(), out.avatars.begin(), out.avatars.end());
            events().push(std::move(event));
        }
        for (std::vector<U8>& appearance : out.appearances)
        {
            Event event;
            event.type = CF_EVENT_AVATAR_APPEARANCE;
            event.data = std::move(appearance);
            events().push(std::move(event));
        }
        for (auto& entry : mItems)
        {
            Item& item = *entry.second;
            if (!item.isAvatar || !item.shown || item.appearance.empty())
            {
                continue;
            }
            LLViewerObject* object = item.drawable->getVObj();
            LLVOAvatar* avatar = object ? object->asAvatar() : nullptr;
            if (!avatar || avatar->isDead())
            {
                continue;
            }
            Event event;
            if (buildMotions(avatar, item, event.data))
            {
                event.type = CF_EVENT_AVATAR_MOTIONS;
                events().push(std::move(event));
            }
        }
        if (out.attachmentCount > 0)
        {
            Event event;
            event.type = CF_EVENT_ATTACHMENTS_UPDATED;
            appendBytes(event.data, &out.attachmentCount, 1);
            event.data.insert(event.data.end(), out.attachments.begin(), out.attachments.end());
            events().push(std::move(event));
        }
        {
            cf_hud hud{};
            std::vector<cf_hud_point> points;
            glm::mat4 proj, model;
            if (LLPipeline::sShowHUDAttachments && !gDisconnected && get_hud_matrices(proj, model))
            {
                hud.visible = 1;
                hud.zoom = gAgentCamera.mHUDCurZoom;
                glm::mat4 unity_to_sl(1.f);
                unity_to_sl[1][1] = 0.f;
                unity_to_sl[2][2] = 0.f;
                unity_to_sl[1][2] = 1.f;
                unity_to_sl[2][1] = 1.f;
                const glm::mat4 view = model * unity_to_sl;
                memcpy(hud.view, glm::value_ptr(view), sizeof(hud.view));
                memcpy(hud.projection, glm::value_ptr(proj), sizeof(hud.projection));
                for (const auto& entry : gAgentAvatarp->mAttachmentPoints)
                {
                    LLViewerJointAttachment* attachment = entry.second;
                    if (attachment && attachment->getIsHUDAttachment())
                    {
                        cf_hud_point point{};
                        point.id = entry.first;
                        put(point.position, toUnity(attachment->getWorldPosition()));
                        const LLQuaternion q = toUnity(attachment->getWorldRotation());
                        for (S32 k = 0; k < 4; ++k)
                        {
                            point.rotation[k] = q.mQ[k];
                        }
                        points.push_back(point);
                    }
                }
            }
            hud.point_count = static_cast<S32>(points.size());
            std::vector<U8> payload;
            appendBytes(payload, &hud, 1);
            if (!points.empty())
            {
                appendBytes(payload, points.data(), points.size());
            }
            if (payload != mLastHud)
            {
                mLastHud = payload;
                Event event;
                event.type = CF_EVENT_HUD;
                event.data = std::move(payload);
                events().push(std::move(event));
            }
        }

        auto push_ids = [](int32_t type, std::vector<U32>& ids)
        {
            if (ids.empty())
            {
                return;
            }
            Event event;
            event.type = type;
            const S32 count = static_cast<S32>(ids.size());
            appendBytes(event.data, &count, 1);
            appendBytes(event.data, ids.data(), ids.size());
            ids.clear();
            events().push(std::move(event));
        };
        if (mPendingOcclusionCount > 0)
        {
            Event event;
            event.type = CF_EVENT_OCCLUSION_QUERIES;
            appendBytes(event.data, &mPendingOcclusionCount, 1);
            event.data.insert(event.data.end(), mPendingOcclusionQueries.begin(), mPendingOcclusionQueries.end());
            events().push(std::move(event));
            mPendingOcclusionQueries.clear();
            mPendingOcclusionCount = 0;
        }
        push_ids(CF_EVENT_ATTACHMENTS_REMOVED, mRemovedAttachments);
        push_ids(CF_EVENT_AVATARS_REMOVED, mRemovedAvatars);
        push_ids(CF_EVENT_OBJECTS_REMOVED, mRemovedObjects);
        for (U64 key : mReleasedGeometry)
        {
            Event event;
            event.type = CF_EVENT_GEOMETRY_RELEASED;
            appendBytes(event.data, &key, 1);
            events().push(std::move(event));
        }
        mReleasedGeometry.clear();

        flushBatches();
        emitMotion();

        if (mAnimation.busy())
        {
            mAnimation.flush(shownAvatars(), mFrameClock);
        }
    }

    std::vector<AnimationEmitter::Shown> RenderEmitter::shownAvatars() const
    {
        std::vector<AnimationEmitter::Shown> shown;
        for (const auto& entry : mItems)
        {
            const Item& item = *entry.second;
            if (!item.isAvatar || !item.shown || !item.drawable || item.objectId == 0)
            {
                continue;
            }
            LLViewerObject* object = item.drawable->getVObj();
            if (LLVOAvatar* avatar = object ? object->asAvatar() : nullptr)
            {
                shown.push_back({ avatar, item.objectId });
            }
        }
        return shown;
    }

    void RenderEmitter::reset()
    {
        mOriginShiftPending = false;

        for (auto& entry : mItems)
        {
            hide(*entry.second);
        }
        releaseAllBatches();
        flush();
        mItems.clear();
        mDirty.clear();
        mMotionSent.clear();
        mAvatarRootSent.clear();
        mMotionRegionsSent.clear();
        mWaitingTextures.clear();
        mGeometries.clear();
        mGeometryByKey.clear();
        mShapes.clear();
        mSkins.clear();
        mReleasedGeometry.clear();
        mRemovedObjects.clear();
        mRemovedAttachments.clear();
        mRemovedAvatars.clear();
        mAnimationKeys.clear();
        mNextAnimationKey = 1;
        mOcclusionQueries.clear();
        mPendingOcclusionQueries.clear();
        mPendingOcclusionCount = 0;
        mOccludedObjects.clear();
        mBatchTextureGroups.clear();
        mReleasedBatchBuffers.clear();
        mReleasedBatchGroups.clear();
        mLastBatchVisible.clear();
        mAnimation.reset();
    }


    void RenderEmitter::dumpObject(LLViewerObject* object, bool root, const std::string& indent)
    {
        if (!object)
        {
            return;
        }
        std::ostringstream line;
        LLVOVolume* volume = object->getPCode() == LL_PCODE_VOLUME ? (LLVOVolume*)object : nullptr;
        LLDrawable* drawable = object->mDrawable;
        Item* item = drawable ? find(drawable) : nullptr;
        line << "[dump] " << indent << (root ? "root " : "child ") << object->getID() << " local " << object->getLocalID()
             << " " << volumeType(volume);
        if (root)
        {
            line << " point " << static_cast<S32>(ATTACHMENT_ID_FROM_STATE(object->getAttachmentState()));
        }
        if (volume)
        {
            line << " lod " << volume->getLOD();
            if (LLVolume* v = volume->getVolume())
            {
                line << " (volume detail " << LLVolumeLODGroup::getVolumeDetailFromScale(v->getDetail())
                     << ", " << v->getNumVolumeFaces() << " faces)";
            }
            if (volume->isMesh())
            {
                const LLUUID mesh_id = volume->getVolume() ? volume->getVolume()->getParams().getSculptID() : LLUUID::null;
                line << " mesh " << mesh_id << " header " << (gMeshRepo.hasHeader(mesh_id) ? "yes" : "no");
                if (volume->getVolume())
                {
                    line << " actual-lod " << gMeshRepo.getActualMeshLOD(volume->getVolume()->getParams(), volume->getLOD());
                    line << " asset " << (volume->getVolume()->isMeshAssetLoaded() ? "loaded" : "not loaded");
                }
                bool lod_pending = false;
                for (S32 lod = 0; lod < 4; ++lod)
                {
                    lod_pending = lod_pending || gMeshRepo.mLoadingMeshes[lod].count(mesh_id) > 0;
                }
                line << (lod_pending ? " lod-pending" : "");
                if (volume->isRiggedMesh() || gMeshRepo.mSkinMap.count(mesh_id))
                {
                    line << " skin " << (gMeshRepo.mSkinMap.count(mesh_id) ? "loaded"
                                         : gMeshRepo.mLoadingSkins.count(mesh_id) ? "pending"
                                         : volume->isSkinInfoUnavaliable() ? "unavailable" : "not requested");
                }
            }
        }
        line << " drawable " << (drawable ? (drawable->isDead() ? "dead" : "yes") : "no");
        if (drawable)
        {
            line << " rigged " << (drawable->isState(LLDrawable::RIGGED) ? 1 : 0)
                 << " visible " << (drawable->isVisible() ? 1 : 0)
                 << " active " << (drawable->isActive() ? 1 : 0);
        }
        if (item)
        {
            line << " | bridge: rebuilt " << item->geometryReady << " geometry-emitted " << item->geometryEmitted
                 << " key " << item->geometryKey << " shown " << item->shown << " attached " << item->attached
                 << " id " << item->objectId << " textures " << item->textures.size()
                 << " bake-mask 0x" << std::hex << item->bakeMask << std::dec << " (" << item->status << ")";
        }
        else
        {
            line << " | bridge: unknown";
        }
        LL_WARNS("libcrystalfrost") << line.str() << LL_ENDL;
    }

    void RenderEmitter::dumpAttachments()
    {
        S32 avatars = 0;
        for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
        {
            LLViewerObject* object = gObjectList.getObject(i);
            LLVOAvatar* avatar = object ? object->asAvatar() : nullptr;
            if (!avatar || avatar->isDead())
            {
                continue;
            }
            ++avatars;
            Item* item = avatar->mDrawable.notNull() ? find(avatar->mDrawable) : nullptr;
            static const char* const APPEARANCE[] = { "normal", "jellydoll", "invisible" };
            const S32 overall = static_cast<S32>(avatar->getOverallAppearance());
            std::ostringstream self;
            if (avatar->isSelf())
            {
                using namespace LLAvatarAppearanceDefines;
                const LLUUID cof_id = LLAppearanceMgr::instance().getCOF();
                self << " | self: startup " << LLStartUp::getStartupStateString()
                     << " inventory-usable " << gInventory.isInventoryUsable()
                     << " background-fetch-done " << LLInventoryModelBackgroundFetch::instance().isEverythingFetched()
                     << " cof " << cof_id << " cof-version " << LLAppearanceMgr::instance().getCOFVersion()
                     << " outfit-chosen " << gAgent.isOutfitChosen()
                     << " wearables-loaded " << gAgentWearables.areWearablesLoaded()
                     << " params-default " << avatar->visualParamWeightsAreDefault()
                     << " head-bake " << avatar->isTextureDefined(TEX_HEAD_BAKED)
                     << " upper-bake " << avatar->isTextureDefined(TEX_UPPER_BAKED)
                     << " lower-bake " << avatar->isTextureDefined(TEX_LOWER_BAKED)
                     << " fully-textured " << avatar->isFullyTextured()
                     << " bakes-downloaded " << avatar->allBakedTexturesCompletelyDownloaded()
                     << " cof-requested " << avatar->mLastUpdateRequestCOFVersion
                     << " cof-received " << avatar->mLastUpdateReceivedCOFVersion
                     << " camera-mode " << gAgentCamera.getCameraMode()
                     << " visible-in-first-person " << LLVOAvatar::sVisibleInFirstPerson
                     << " rlv-showself " << (rlv_handler_t::isEnabled() && gRlvHandler.hasBehaviour(RLV_BHVR_SHOWSELF))
                     << " rlv-showselfhead " << (rlv_handler_t::isEnabled() && gRlvHandler.hasBehaviour(RLV_BHVR_SHOWSELFHEAD));
            }
            if (avatar->isControlAvatar())
            {
                LLVOVolume* root_vol = static_cast<LLControlAvatar*>(avatar)->mRootVolp;
                self << " | control: item " << (item != nullptr) << " status \"" << (item ? item->status : std::string()) << "\""
                     << " dummy " << avatar->mIsDummy << " built " << avatar->isBuilt()
                     << " root " << (root_vol ? root_vol->getID().asString() : std::string("none"))
                     << " root-dead " << (root_vol ? root_vol->isDead() : true)
                     << " root-drawable " << (root_vol && root_vol->mDrawable.notNull())
                     << " root-attachment " << (root_vol && root_vol->isAttachment())
                     << " root-animated " << (root_vol && root_vol->isAnimatedObject())
                     << " root-rigged " << (root_vol && root_vol->mDrawable.notNull() && root_vol->mDrawable->isState(LLDrawable::RIGGED))
                     << " playing " << static_cast<LLControlAvatar*>(avatar)->mPlaying;
                if (root_vol && root_vol->mDrawable.notNull())
                {
                    LLSpatialGroup* group = root_vol->mDrawable->getSpatialGroup();
                    LLSpatialPartition* part = group ? group->getSpatialPartition() : nullptr;
                    LLSpatialBridge* bridge = root_vol->mDrawable->getSpatialBridge();
                    self << " partition " << (part ? (S32)part->mPartitionType : -1)
                         << " own-bridge " << (bridge != nullptr)
                         << " bridge-partition " << (bridge ? (S32)bridge->mPartitionType : -1);
                    if (Item* vol_item = find(root_vol->mDrawable))
                    {
                        self << " volume-status \"" << vol_item->status << "\"";
                    }
                }
            }
            LL_WARNS("libcrystalfrost") << "[dump] avatar " << avatar->getFullname() << " " << avatar->getID()
                                     << (avatar->isSelf() ? " (self)" : "") << (avatar->isControlAvatar() ? " (control)" : "")
                                     << " fully-loaded " << avatar->isFullyLoaded()
                                     << " rezzed-status " << avatar->getRezzedStatus()
                                     << " visible " << avatar->isVisible()
                                     << " appearance " << (overall >= 0 && overall < 3 ? APPEARANCE[overall] : "?")
                                     << " impostor " << avatar->isImpostor()
                                     << " first-appearance " << avatar->mFirstAppearanceMessageReceived
                                     << " attachments " << avatar->getNumAttachments()
                                     << " pending-attachments " << avatar->mPendingAttachment.size()
                                     << " | bridge: shown " << (item ? item->shown : false)
                                     << " id " << (item ? item->objectId : 0)
                                     << " bakes " << (item ? item->bakes.size() : 0) << self.str() << LL_ENDL;
            if (avatar->isSelf())
            {
                using namespace LLAvatarAppearanceDefines;
                LLVOAvatarSelf* self_avatar = static_cast<LLVOAvatarSelf*>(avatar);
                LL_WARNS("libcrystalfrost") << "[dump]   cloud: missing-parts " << self_avatar->getHasMissingParts()
                                         << " shape " << gAgentWearables.getWearableCount(LLWearableType::WT_SHAPE)
                                         << " hair " << gAgentWearables.getWearableCount(LLWearableType::WT_HAIR)
                                         << " eyes " << gAgentWearables.getWearableCount(LLWearableType::WT_EYES)
                                         << " skin " << gAgentWearables.getWearableCount(LLWearableType::WT_SKIN)
                                         << " hair-texture " << self_avatar->isTextureDefined(TEX_HAIR, 0)
                                         << " lower-local " << self_avatar->isLocalTextureDataAvailable(self_avatar->getLayerSet(BAKED_LOWER))
                                         << " upper-local " << self_avatar->isLocalTextureDataAvailable(self_avatar->getLayerSet(BAKED_UPPER))
                                         << LL_ENDL;
                for (S32 b = 0; b < BAKED_NUM_INDICES; ++b)
                {
                    const ETextureIndex te = LLAvatarAppearance::getDictionary()->getBakedTexture((EBakedTextureIndex)b)->mTextureIndex;
                    LLViewerTexture* image = avatar->getImage(te, 0);
                    LLViewerFetchedTexture* fetched = image ? LLViewerTextureManager::staticCastToFetchedTexture(image, true) : nullptr;
                    std::ostringstream fetch;
                    if (mFetcher && image)
                    {
                        S32 callbacks = 0;
                        std::string fetch_url;
                        F64 state_age = 0.0;
                        const S32 state = mFetcher->debugState(image->getID(), callbacks, fetch_url, state_age);
                        fetch << " | fetch: state " << state << " for " << llformat("%.1f", state_age) << " s"
                              << " callbacks " << callbacks << " url " << fetch_url;
                    }
                    LL_WARNS("libcrystalfrost") << "[dump]   bake " << b << " te " << (S32)te
                                             << " id " << (image ? image->getID() : LLUUID::null)
                                             << " defined " << self_avatar->isTextureDefined(te, 0)
                                             << " gl " << (image ? image->hasGLTexture() : false)
                                             << " discard " << (fetched ? fetched->getDiscardLevel() : -2)
                                             << " missing " << (fetched ? fetched->isMissingAsset() : false)
                                             << " callbacks " << (fetched ? fetched->hasCallbacks() : false)
                                             << " type " << (fetched ? (S32)fetched->getFTType() : -1)
                                             << " url " << (fetched ? fetched->getUrl() : std::string())
                                             << fetch.str() << LL_ENDL;
                }
            }
            for (const LLPointer<LLViewerObject>& pending : avatar->mPendingAttachment)
            {
                if (pending.notNull())
                {
                    LL_WARNS("libcrystalfrost") << "[dump]   pending " << pending->getID() << " local " << pending->getLocalID()
                                             << " point " << static_cast<S32>(ATTACHMENT_ID_FROM_STATE(pending->getAttachmentState()))
                                             << " dead " << pending->isDead() << LL_ENDL;
                }
            }
            for (const auto& point : avatar->mAttachmentPoints)
            {
                LLViewerJointAttachment* attachment = point.second;
                if (!attachment || attachment->mAttachedObjects.empty())
                {
                    continue;
                }
                LL_WARNS("libcrystalfrost") << "[dump]   point " << point.first << " " << attachment->getName()
                                         << (attachment->getIsHUDAttachment() ? " (HUD)" : "")
                                         << " objects " << attachment->mAttachedObjects.size()
                                         << " visible " << attachment->getVisibleInFirstPerson() << LL_ENDL;
                for (const auto& attached : attachment->mAttachedObjects)
                {
                    LLViewerObject* root = attached.get();
                    Item* root_item = (root && root->mDrawable.notNull()) ? find(root->mDrawable) : nullptr;
                    LL_WARNS("libcrystalfrost") << "[dump]     " << (root ? root->getID() : LLUUID::null)
                                             << " hidden-attachment " << (root_item ? root_item->hiddenAttachment : false)
                                             << " drawable-visible " << (root && root->mDrawable.notNull() ? root->mDrawable->isVisible() : false)
                                             << LL_ENDL;
                }
                for (const auto& attached : attachment->mAttachedObjects)
                {
                    LLViewerObject* root = attached.get();
                    dumpObject(root, true, "    ");
                    if (root)
                    {
                        for (LLViewerObject* child : root->getChildren())
                        {
                            dumpObject(child, false, "      ");
                        }
                    }
                }
            }
        }
        S32 orphans = 0;
        for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
        {
            LLViewerObject* object = gObjectList.getObject(i);
            if (object && object->isOrphaned())
            {
                ++orphans;
                LL_WARNS("libcrystalfrost") << "[dump] orphan " << object->getID() << " local " << object->getLocalID()
                                         << " pcode " << static_cast<S32>(object->getPCode())
                                         << " attachment-state " << static_cast<S32>(object->getAttachmentState())
                                         << " region " << (object->getRegion() ? object->getRegion()->getName() : std::string("?"))
                                         << LL_ENDL;
            }
        }
        if (mFetcher)
        {
            LL::WorkQueue::ptr_t main_queue = LL::WorkQueue::getInstance("mainloop");
            LL_WARNS("libcrystalfrost") << "[dump] textures: " << mFetcher->debugSummary()
                                     << " mainloop-queue " << (main_queue ? static_cast<S64>(main_queue->size()) : -1)
                                     << LL_ENDL;
        }
        LL_WARNS("libcrystalfrost") << "[dump] " << avatars << " avatars, " << gObjectList.getNumObjects() << " objects, "
                                 << orphans << " orphans (" << gObjectList.getOrphanParentCount() << " missing parents, "
                                 << gObjectList.getOrphanCount() << " orphaned children), " << mGeometryByKey.size()
                                 << " geometries, " << mItems.size() << " bridge items" << LL_ENDL;
    }

    //------------------------------------------------------------------------------------------------------------
    //------------------------------------------------------------------------------------------------------------

    struct RenderEmitter::SkinSpan
    {
        U32         start = 0;
        U32         count = 0;
        const Skin* skin = nullptr;
    };

    struct RenderEmitter::FlexBuffer
    {
        struct Face
        {
            U32 start = 0;
            U32 count = 0;
            U32 block = 0;
        };
        std::vector<cf_batch_flexi> blocks;
        std::vector<Face>           faces;
        bool                        flexi = false;
    };

    struct RenderEmitter::BatchGroup
    {
        U32                                       id = 0;
        bool                                      rebuilt = false;
        bool                                      meshDirty = false;
        bool                                      sent = false;
        std::vector<const LLVertexBuffer*>        buffers;
        std::vector<std::vector<cf_batch_range>>  ranges;
        std::vector<std::vector<cf_batch_range>>  bumpRanges;
        std::vector<std::vector<std::vector<U32>>> shadowRuns;
        std::vector<std::vector<SkinSpan>>        skinSpans;
        std::vector<FlexBuffer>                   flex;
        std::vector<LLUUID>                       textures;
        std::vector<LLUUID>                       linearTextures;
        std::vector<const void*>                  matrices;
    };

    struct RenderEmitter::BatchMatrix
    {
        const LLMatrix4*                 model = nullptr;
        LLPointer<LLDrawable>            owner;
        std::shared_ptr<const LLMatrix4> texture;
        S32                              refs = 0;
        bool                             sent = false;
        bool                             composed = false;
        cf_batch_matrix                  last{};
        LLVector3                        spinPosition;
        LLQuaternion                     spinBase;
        LLVector3                        spinScale;
        LLVector3                        spinRootPosition;
        LLQuaternion                     spinRootRotation;
        LLVector3                        spinOmega;
    };

    namespace
    {
        bool skipBatchPass(U32 pass)
        {
            switch (pass)
            {
            case LLRenderPass::PASS_INVISIBLE: case LLRenderPass::PASS_INVISIBLE_RIGGED:
            case LLRenderPass::PASS_INVISI_SHINY: case LLRenderPass::PASS_INVISI_SHINY_RIGGED:
            case LLRenderPass::PASS_ALPHA_INVISIBLE: case LLRenderPass::PASS_ALPHA_INVISIBLE_RIGGED:
            case LLRenderPass::PASS_POST_BUMP: case LLRenderPass::PASS_POST_BUMP_RIGGED:
                return true;
            default:
                return false;
            }
        }

        bool isMaskPass(U32 pass)
        {
            switch (pass)
            {
            case LLRenderPass::PASS_ALPHA_MASK: case LLRenderPass::PASS_FULLBRIGHT_ALPHA_MASK:
            case LLRenderPass::PASS_MATERIAL_ALPHA_MASK: case LLRenderPass::PASS_SPECMAP_MASK:
            case LLRenderPass::PASS_NORMMAP_MASK: case LLRenderPass::PASS_NORMSPEC_MASK:
            case LLRenderPass::PASS_GLTF_PBR_ALPHA_MASK:
                return true;
            default:
                return false;
            }
        }

        bool isEmissivePass(U32 pass)
        {
            switch (pass)
            {
            case LLRenderPass::PASS_MATERIAL_ALPHA_EMISSIVE: case LLRenderPass::PASS_SPECMAP_EMISSIVE:
            case LLRenderPass::PASS_NORMMAP_EMISSIVE: case LLRenderPass::PASS_NORMSPEC_EMISSIVE:
                return true;
            default:
                return false;
            }
        }

        bool isGlowPass(U32 pass)
        {
            return pass == LLRenderPass::PASS_GLOW || pass == LLRenderPass::PASS_GLTF_GLOW;
        }

        bool isAlphaPoolPass(U32 pass)
        {
            return pass == LLRenderPass::PASS_ALPHA || pass == LLRenderPass::PASS_ALPHA_MASK
                || pass == LLRenderPass::PASS_FULLBRIGHT_ALPHA_MASK;
        }

        void identityTransform(cf_texture_transform& t)
        {
            t.m[0] = 1.f; t.m[1] = 0.f; t.m[2] = 0.f; t.m[3] = 1.f;
            t.offset[0] = 0.5f; t.offset[1] = 0.5f;
        }

        void textureMatrixTransform(const LLMatrix4& m, cf_texture_transform& t)
        {
            t.m[0] = m.mMatrix[0][0];
            t.m[1] = m.mMatrix[1][0];
            t.m[2] = m.mMatrix[0][1];
            t.m[3] = m.mMatrix[1][1];
            t.offset[0] = 0.5f * (m.mMatrix[0][0] + m.mMatrix[1][0]) + m.mMatrix[3][0];
            t.offset[1] = 0.5f * (m.mMatrix[0][1] + m.mMatrix[1][1]) + m.mMatrix[3][1];
        }

        void modelMatrix(const LLMatrix4& m, F32 object_to_world[12], F32 world_to_object[12])
        {
            static const S32 p[3] = { 0, 2, 1 };
            F32 r[3][3];
            F32 t[3];
            for (S32 i = 0; i < 3; ++i)
            {
                for (S32 j = 0; j < 3; ++j)
                {
                    r[i][j] = m.mMatrix[p[j]][p[i]];
                }
                t[i] = m.mMatrix[3][p[i]];
            }
            for (S32 j = 0; j < 3; ++j)
            {
                for (S32 i = 0; i < 3; ++i)
                {
                    object_to_world[j * 3 + i] = r[i][j];
                }
                object_to_world[9 + j] = t[j];
            }
            const F32 det = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1])
                          - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0])
                          + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
            const F32 inv_det = std::fabs(det) > 1e-12f ? 1.f / det : 0.f;
            F32 inv[3][3];
            inv[0][0] = (r[1][1] * r[2][2] - r[1][2] * r[2][1]) * inv_det;
            inv[0][1] = (r[0][2] * r[2][1] - r[0][1] * r[2][2]) * inv_det;
            inv[0][2] = (r[0][1] * r[1][2] - r[0][2] * r[1][1]) * inv_det;
            inv[1][0] = (r[1][2] * r[2][0] - r[1][0] * r[2][2]) * inv_det;
            inv[1][1] = (r[0][0] * r[2][2] - r[0][2] * r[2][0]) * inv_det;
            inv[1][2] = (r[0][2] * r[1][0] - r[0][0] * r[1][2]) * inv_det;
            inv[2][0] = (r[1][0] * r[2][1] - r[1][1] * r[2][0]) * inv_det;
            inv[2][1] = (r[0][1] * r[2][0] - r[0][0] * r[2][1]) * inv_det;
            inv[2][2] = (r[0][0] * r[1][1] - r[0][1] * r[1][0]) * inv_det;
            for (S32 j = 0; j < 3; ++j)
            {
                for (S32 i = 0; i < 3; ++i)
                {
                    world_to_object[j * 3 + i] = inv[i][j];
                }
            }
            for (S32 i = 0; i < 3; ++i)
            {
                world_to_object[9 + i] = -(inv[i][0] * t[0] + inv[i][1] * t[1] + inv[i][2] * t[2]);
            }
        }

    }

    // static
    bool RenderEmitter::isBatched(LLSpatialGroup* group)
    {
        LLSpatialPartition* part = group ? group->getSpatialPartition() : nullptr;
        if (!part)
        {
            return false;
        }
        if (part->asBridge())
        {
            return part->mPartitionType == LLViewerRegion::PARTITION_BRIDGE
                || part->mPartitionType == LLViewerRegion::PARTITION_AVATAR
                || part->mPartitionType == LLViewerRegion::PARTITION_CONTROL_AV;
        }
        return part->mPartitionType == LLViewerRegion::PARTITION_VOLUME;
    }

    static bool batchGroupLive(LLSpatialGroup* group)
    {
        if (group->isDead())
        {
            return false;
        }
        LLSpatialPartition* part = group->getSpatialPartition();
        LLSpatialBridge* bridge = part ? part->asBridge() : nullptr;
        return !bridge || (!bridge->isDead() && bridge->mDrawable && !bridge->mDrawable->isDead());
    }

    void RenderEmitter::onVertexBufferDestroyed(const LLVertexBuffer* buffer)
    {
        auto it = mBatchBufferIds.find(buffer);
        if (it != mBatchBufferIds.end())
        {
            mReleasedBatchBuffers.push_back(it->second);
            mBatchBufferIds.erase(it);
        }
    }

    void RenderEmitter::onSpatialGroupRebuilt(LLSpatialGroup* group, bool mesh_only)
    {
        if (!isBatched(group))
        {
            return;
        }
        std::unique_ptr<BatchGroup>& slot = mBatchGroups[group];
        if (!slot)
        {
            slot = std::make_unique<BatchGroup>();
            slot->id = mNextBatchGroupId++;
        }
        if (mesh_only)
        {
            slot->meshDirty = true;
        }
        else
        {
            slot->rebuilt = true;
        }
    }

    void RenderEmitter::onSpatialGroupDestroyed(LLSpatialGroup* group)
    {
        auto it = mBatchGroups.find(group);
        if (it == mBatchGroups.end())
        {
            return;
        }
        if (it->second->sent)
        {
            mReleasedBatchGroups.push_back(it->second->id);
        }
        releaseBatchRefs(group, *it->second);
        mBatchGroups.erase(it);
    }

    void RenderEmitter::releaseAllBatches()
    {
        for (auto& entry : mBatchGroups)
        {
            if (entry.second->sent)
            {
                mReleasedBatchGroups.push_back(entry.second->id);
            }
            releaseBatchRefs(entry.first, *entry.second);
        }
        mBatchGroups.clear();
        mBatchMatrices.clear();
        for (auto& entry : mBatchBufferIds)
        {
            mReleasedBatchBuffers.push_back(entry.second);
        }
        mBatchBufferIds.clear();
    }

    void RenderEmitter::onSpatialGroupDrawsCleared(LLSpatialGroup* group)
    {
        auto it = mBatchGroups.find(group);
        if (it != mBatchGroups.end())
        {
            it->second->rebuilt = true;
        }
    }

    void RenderEmitter::releaseBatchRefs(LLSpatialGroup* group, BatchGroup& batch)
    {
        if (mFetcher)
        {
            for (const LLUUID& id : batch.textures)
            {
                mFetcher->release(id);
            }
            for (const LLUUID& id : batch.linearTextures)
            {
                mFetcher->releaseLinear(id);
            }
        }
        for (const LLUUID& id : batch.textures)
        {
            auto it = mBatchTextureGroups.find(id);
            if (it != mBatchTextureGroups.end())
            {
                it->second.erase(group);
                if (it->second.empty())
                {
                    mBatchTextureGroups.erase(it);
                }
            }
        }
        for (const void* key : batch.matrices)
        {
            auto it = mBatchMatrices.find(key);
            if (it != mBatchMatrices.end() && --it->second->refs <= 0)
            {
                mBatchMatrices.erase(it);
            }
        }
        batch.textures.clear();
        batch.linearTextures.clear();
        batch.matrices.clear();
    }

    void RenderEmitter::collectFlex(LLSpatialGroup* group, const std::vector<const LLVertexBuffer*>& buffers,
                                    std::vector<FlexBuffer>& out)
    {
        out.assign(buffers.size(), FlexBuffer());
        for (LLSpatialGroup::element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
        {
            LLDrawable* drawable = (LLDrawable*)(*i)->getDrawable();
            if (!drawable || drawable->isDead())
            {
                continue;
            }
            LLVOVolume* vobj = drawable->getVOVolume();
            LLVolume* volume = vobj ? vobj->getVolume() : nullptr;
            if (!volume)
            {
                continue;
            }
            const LLFlexibleObjectData* data = vobj->getFlexibleObjectData();
            const bool flexi = data && volume->getParams().getPathParams().getCurveType() == LL_PCODE_PATH_FLEXIBLE
                               && volume->getPath().getPathLength() == CF_FLEXI_RINGS;
            const LLMatrix4* model = drawable->isState(LLDrawable::ANIMATED_CHILD) ? &drawable->getWorldMatrix()
                                   : drawable->isActive() ? &drawable->getRenderMatrix()
                                   : drawable->getRegion() ? &drawable->getRegion()->mRenderMatrix : nullptr;
            U64 object_key = 0;
            if (flexi)
            {
                std::memcpy(&object_key, vobj->getID().mData, sizeof(object_key));
                object_key = object_key ? object_key : 1;
            }
            for (S32 f = 0; f < drawable->getNumFaces(); ++f)
            {
                LLFace* face = drawable->getFace(f);
                if (!face || face->isState(LLFace::RIGGED) || face->getVertexBuffer() == nullptr || face->getGeomCount() == 0)
                {
                    continue;
                }
                const size_t b = std::find(buffers.begin(), buffers.end(), face->getVertexBuffer()) - buffers.begin();
                if (b == buffers.size())
                {
                    continue;
                }
                FlexBuffer& flex = out[b];
                const U64 matrix_key = batchKey(model);
                size_t block = 0;
                for (; block < flex.blocks.size(); ++block)
                {
                    if (flex.blocks[block].matrix_key == matrix_key && flex.blocks[block].object_key == object_key)
                    {
                        break;
                    }
                }
                if (block == flex.blocks.size())
                {
                    cf_batch_flexi entry{};
                    entry.matrix_key = matrix_key;
                    entry.object_key = object_key;
                    entry.palette_count = flexi ? static_cast<U32>(CF_FLEXI_RINGS) : 1u;
                    if (flexi)
                    {
                        flex.flexi = true;
                        entry.softness = llclamp(data->getSimulateLOD(), 0, (S32)FLEXIBLE_OBJECT_MAX_SECTIONS);
                        entry.gravity = data->getGravity();
                        entry.air_friction = data->getAirFriction();
                        entry.wind_sensitivity = data->getWindSensitivity();
                        entry.tension = data->getTension();
                        const LLVector3 force = data->getUserForce();
                        entry.force[0] = force.mV[VX]; entry.force[1] = force.mV[VZ]; entry.force[2] = force.mV[VY];
                        const LLMatrix4& xform = vobj->getRelativeXform();
                        const LLVector3 base = LLVector3(0.f, 0.f, -0.5f) * xform;
                        const LLVector3 axis = LLVector3(0.f, 0.f, 0.5f) * xform - base;
                        entry.base[0] = base.mV[VX]; entry.base[1] = base.mV[VZ]; entry.base[2] = base.mV[VY];
                        entry.axis[0] = axis.mV[VX]; entry.axis[1] = axis.mV[VZ]; entry.axis[2] = axis.mV[VY];
                    }
                    flex.blocks.push_back(entry);
                }
                flex.faces.push_back(FlexBuffer::Face{ static_cast<U32>(face->getGeomIndex()), static_cast<U32>(face->getGeomCount()),
                                                       static_cast<U32>(block) });
            }
        }
        for (FlexBuffer& flex : out)
        {
            if (!flex.flexi)
            {
                flex = FlexBuffer();
                continue;
            }
            U32 palette = 0;
            for (cf_batch_flexi& block : flex.blocks)
            {
                block.palette_base = palette;
                palette += block.palette_count;
            }
        }
    }

    void RenderEmitter::emitBatchBuffer(const LLVertexBuffer* buffer, U64 id, const std::vector<cf_batch_range>& ranges,
                                        const std::vector<std::vector<U32>>& shadow_runs, const std::vector<SkinSpan>& skins,
                                        const FlexBuffer* flex, const std::vector<cf_batch_range>& bump_ranges)
    {
        const U32 vertex_count = buffer->getNumVerts();
        const U32 index_count = buffer->getNumIndices();
        const size_t first_run = ranges.size() - std::min(ranges.size(), shadow_runs.size());
        U32 run_indices = 0;
        for (const std::vector<U32>& run : shadow_runs)
        {
            for (U32 r : run)
            {
                run_indices += r < first_run ? ranges[r].index_count : 0;
            }
        }
        const U32 total_indices = index_count + run_indices;
        const U8* data = buffer->getMappedData();
        const U8* index_data = buffer->getMappedIndices();
        if (!data || (index_count > 0 && !index_data))
        {
            return;
        }
        const U32 mask = buffer->getTypeMask();
        auto block = [&](LLVertexBuffer::AttributeType type) -> const U8*
        {
            return (mask & (1u << type)) ? data + buffer->getOffset(type) : nullptr;
        };
        const U8* positions = block(LLVertexBuffer::TYPE_VERTEX);
        const U8* normals = block(LLVertexBuffer::TYPE_NORMAL);
        const U8* tangents = block(LLVertexBuffer::TYPE_TANGENT);
        const U8* tc0 = block(LLVertexBuffer::TYPE_TEXCOORD0);
        const U8* tc1 = block(LLVertexBuffer::TYPE_TEXCOORD1);
        const U8* tc2 = block(LLVertexBuffer::TYPE_TEXCOORD2);
        const U8* colors = block(LLVertexBuffer::TYPE_COLOR);
        const U8* emissive = block(LLVertexBuffer::TYPE_EMISSIVE);
        std::vector<bool> uv0_normal;
        if (!bump_ranges.empty())
        {
            uv0_normal.assign(vertex_count, false);
            for (const cf_batch_range& r : bump_ranges)
            {
                for (U32 v = r.vertex_start; v < r.vertex_start + r.vertex_count && v < vertex_count; ++v)
                {
                    uv0_normal[v] = true;
                }
            }
        }
        const bool texture_index = (mask & (1u << LLVertexBuffer::TYPE_TEXTURE_INDEX)) != 0;
        if (!positions)
        {
            return;
        }
        const U8* weights4 = block(LLVertexBuffer::TYPE_WEIGHT4);
        const bool rigged = weights4 && !skins.empty();
        std::vector<cf_batch_skin> palette;
        std::vector<const Skin*> palette_skins;
        U32 palette_size = 0;
        if (rigged)
        {
            for (const SkinSpan& span : skins)
            {
                if (span.skin && std::find(palette_skins.begin(), palette_skins.end(), span.skin) == palette_skins.end())
                {
                    palette_skins.push_back(span.skin);
                    cf_batch_skin entry{};
                    entry.skin_key = span.skin->key;
                    entry.palette_base = palette_size;
                    entry.joint_count = static_cast<U32>(span.skin->joints.size());
                    palette.push_back(entry);
                    palette_size += entry.joint_count;
                }
            }
        }

        Event event;
        event.type = CF_EVENT_BATCH_BUFFER;
        cf_batch_buffer header{};
        header.id = id;
        header.vertex_count = static_cast<S32>(vertex_count);
        header.index_count = static_cast<S32>(total_indices);
        header.range_count = static_cast<S32>(ranges.size());
        const bool flexi = !rigged && flex && flex->flexi;
        header.flags = rigged ? static_cast<U32>(CF_BATCH_BUFFER_RIGGED) : flexi ? static_cast<U32>(CF_BATCH_BUFFER_FLEXI) : 0u;
        const size_t index_bytes = (static_cast<size_t>(total_indices) * sizeof(U16) + 3) & ~static_cast<size_t>(3);
        event.data.reserve(sizeof(header) + vertex_count * sizeof(cf_batch_vertex) + index_bytes
                           + ranges.size() * sizeof(cf_batch_range));
        appendBytes(event.data, &header, 1);

        const size_t vertex_offset = event.data.size();
        event.data.resize(vertex_offset + vertex_count * sizeof(cf_batch_vertex));
        cf_batch_vertex* out = reinterpret_cast<cf_batch_vertex*>(event.data.data() + vertex_offset);
        for (U32 v = 0; v < vertex_count; ++v)
        {
            cf_batch_vertex& o = out[v];
            const F32* p = reinterpret_cast<const F32*>(positions + v * LLVertexBuffer::sTypeSize[LLVertexBuffer::TYPE_VERTEX]);
            o.position[0] = p[0]; o.position[1] = p[2]; o.position[2] = p[1];
            if (normals)
            {
                const F32* n = reinterpret_cast<const F32*>(normals + v * LLVertexBuffer::sTypeSize[LLVertexBuffer::TYPE_NORMAL]);
                o.normal[0] = n[0]; o.normal[1] = n[2]; o.normal[2] = n[1];
            }
            else
            {
                o.normal[0] = 0.f; o.normal[1] = 1.f; o.normal[2] = 0.f;
            }
            if (tangents)
            {
                const F32* t = reinterpret_cast<const F32*>(tangents + v * LLVertexBuffer::sTypeSize[LLVertexBuffer::TYPE_TANGENT]);
                o.tangent[0] = t[0]; o.tangent[1] = t[2]; o.tangent[2] = t[1]; o.tangent[3] = -t[3];
            }
            else
            {
                o.tangent[0] = 1.f; o.tangent[1] = 0.f; o.tangent[2] = 0.f; o.tangent[3] = 1.f;
            }
            const F32* uv0 = tc0 ? reinterpret_cast<const F32*>(tc0 + v * sizeof(LLVector2)) : nullptr;
            o.uv0[0] = uv0 ? uv0[0] : 0.f;
            o.uv0[1] = uv0 ? uv0[1] : 0.f;
            const F32* uv1 = tc1 && (uv0_normal.empty() || !uv0_normal[v])
                ? reinterpret_cast<const F32*>(tc1 + v * sizeof(LLVector2)) : uv0;
            o.uv1[0] = uv1 ? uv1[0] : 0.f;
            o.uv1[1] = uv1 ? uv1[1] : 0.f;
            const F32* uv2 = tc2 ? reinterpret_cast<const F32*>(tc2 + v * sizeof(LLVector2)) : uv0;
            o.uv2[0] = uv2 ? uv2[0] : 0.f;
            o.uv2[1] = uv2 ? uv2[1] : 0.f;
            if (colors)
            {
                std::memcpy(o.color, colors + v * sizeof(LLColor4U), 4);
            }
            else
            {
                o.color[0] = o.color[1] = o.color[2] = o.color[3] = 255;
            }
            if (emissive)
            {
                std::memcpy(o.emissive, emissive + v * sizeof(LLColor4U), 4);
            }
            else
            {
                o.emissive[0] = o.emissive[1] = o.emissive[2] = o.emissive[3] = 0;
            }
            if (texture_index)
            {
                const S32 index = reinterpret_cast<const S32*>(p)[3];
                o.emissive[0] = static_cast<U8>(index >= 0 && index < CF_BATCH_MAX_TEXTURES ? index : 0);
            }
        }

        const size_t index_offset = event.data.size();
        event.data.resize(index_offset + index_bytes, 0);
        U16* indices = reinterpret_cast<U16*>(event.data.data() + index_offset);
        const U16* src = reinterpret_cast<const U16*>(index_data);
        U32 k = 0;
        for (; k + 2 < index_count; k += 3)
        {
            indices[k] = src[k];
            indices[k + 1] = src[k + 2];
            indices[k + 2] = src[k + 1];
        }
        for (; k < index_count; ++k)
        {
            indices[k] = src[k];
        }
        std::vector<cf_batch_range> out_ranges = ranges;
        U32 cursor = index_count;
        for (size_t s = 0; s < shadow_runs.size() && first_run + s < out_ranges.size(); ++s)
        {
            cf_batch_range& run = out_ranges[first_run + s];
            run = cf_batch_range{};
            run.index_start = cursor;
            U32 vertex_start = UINT32_MAX, vertex_end = 0;
            for (U32 r : shadow_runs[s])
            {
                if (r >= first_run)
                {
                    continue;
                }
                const cf_batch_range& source = ranges[r];
                if (source.index_start + source.index_count > index_count)
                {
                    continue;
                }
                std::memcpy(indices + cursor, indices + source.index_start, source.index_count * sizeof(U16));
                cursor += source.index_count;
                vertex_start = std::min(vertex_start, source.vertex_start);
                vertex_end = std::max(vertex_end, source.vertex_start + source.vertex_count);
            }
            run.index_count = cursor - run.index_start;
            run.vertex_start = run.index_count > 0 ? vertex_start : 0;
            run.vertex_count = run.index_count > 0 ? vertex_end - vertex_start : 0;
        }
        appendBytes(event.data, out_ranges.data(), out_ranges.size());

        if (rigged)
        {
            cf_batch_skins skins_header{};
            skins_header.skin_count = static_cast<S32>(palette.size());
            skins_header.palette_size = static_cast<S32>(palette_size);
            appendBytes(event.data, &skins_header, 1);
            appendBytes(event.data, palette.data(), palette.size());
            const size_t weights_offset = event.data.size();
            event.data.resize(weights_offset + vertex_count * sizeof(cf_batch_weights));
            cf_batch_weights* weights = reinterpret_cast<cf_batch_weights*>(event.data.data() + weights_offset);
            for (U32 v = 0; v < vertex_count; ++v)
            {
                weights[v] = cf_batch_weights{};
                weights[v].weights[0] = 1.f;
            }
            for (const SkinSpan& span : skins)
            {
                if (!span.skin)
                {
                    continue;
                }
                const U32 base = palette[std::find(palette_skins.begin(), palette_skins.end(), span.skin)
                                         - palette_skins.begin()].palette_base;
                const S32 joints = static_cast<S32>(span.skin->joints.size());
                const U32 end = std::min(span.start + span.count, vertex_count);
                for (U32 v = span.start; v < end; ++v)
                {
                    const F32* wv = reinterpret_cast<const F32*>(weights4 + v * LLVertexBuffer::sTypeSize[LLVertexBuffer::TYPE_WEIGHT4]);
                    cf_batch_weights& w = weights[v];
                    F32 total = 0.f;
                    for (S32 k = 0; k < 4; ++k)
                    {
                        S32 joint = static_cast<S32>(wv[k]);
                        const F32 weight = wv[k] - static_cast<F32>(joint);
                        if (joint < 0 || joint >= joints)
                        {
                            joint = 0;
                        }
                        w.joints[k] = static_cast<U16>(base + joint);
                        w.weights[k] = weight > 0.f ? weight : 0.f;
                        total += w.weights[k];
                    }
                    if (total > 0.f)
                    {
                        for (F32& weight : w.weights)
                        {
                            weight /= total;
                        }
                    }
                    else
                    {
                        w.joints[0] = static_cast<U16>(base);
                        w.weights[0] = 1.f;
                    }
                }
            }
        }
        if (flexi)
        {
            cf_batch_flexis flex_header{};
            flex_header.block_count = static_cast<S32>(flex->blocks.size());
            for (const cf_batch_flexi& block : flex->blocks)
            {
                flex_header.palette_size += static_cast<S32>(block.palette_count);
            }
            appendBytes(event.data, &flex_header, 1);
            appendBytes(event.data, flex->blocks.data(), flex->blocks.size());
            const size_t weights_offset = event.data.size();
            event.data.resize(weights_offset + vertex_count * sizeof(cf_batch_weights));
            cf_batch_weights* weights = reinterpret_cast<cf_batch_weights*>(event.data.data() + weights_offset);
            const cf_batch_vertex* vertices = reinterpret_cast<const cf_batch_vertex*>(event.data.data() + vertex_offset);
            for (U32 v = 0; v < vertex_count; ++v)
            {
                weights[v] = cf_batch_weights{};
                weights[v].weights[0] = 1.f;
            }
            for (const FlexBuffer::Face& face : flex->faces)
            {
                const cf_batch_flexi& block = flex->blocks[face.block];
                const U32 end = std::min(face.start + face.count, vertex_count);
                const F32 length_sq = block.axis[0] * block.axis[0] + block.axis[1] * block.axis[1] + block.axis[2] * block.axis[2];
                for (U32 v = face.start; v < end; ++v)
                {
                    S32 ring = 0;
                    if (block.object_key != 0 && length_sq > 0.f)
                    {
                        const F32* p = vertices[v].position;
                        const F32 t = ((p[0] - block.base[0]) * block.axis[0] + (p[1] - block.base[1]) * block.axis[1]
                                       + (p[2] - block.base[2]) * block.axis[2]) / length_sq;
                        ring = llclamp(ll_round(t * (F32)(CF_FLEXI_RINGS - 1)), 0, CF_FLEXI_RINGS - 1);
                    }
                    weights[v].joints[0] = static_cast<U16>(block.palette_base + static_cast<U32>(ring));
                }
            }
        }
        events().push(std::move(event));
    }

    void RenderEmitter::emitBatchGroup(LLSpatialGroup* group, BatchGroup& batch)
    {
        std::vector<cf_batch_draw> draws;
        std::vector<U8> glow_data;
        S32 glow_count = 0;
        std::vector<const LLVertexBuffer*> buffers;
        std::vector<std::vector<cf_batch_range>> ranges;
        std::vector<std::vector<cf_batch_range>> bump_ranges;
        std::vector<LLUUID> textures;
        std::vector<LLUUID> linear_textures;
        std::vector<const void*> matrices;
        std::map<std::tuple<size_t, U64, U32>, std::vector<size_t>> shadow_sets;
        LLSpatialPartition* group_part = group->getSpatialPartition();
        LLSpatialBridge* group_bridge = group_part ? group_part->asBridge() : nullptr;
        const bool animated = group_bridge && group_part->mPartitionType == LLViewerRegion::PARTITION_CONTROL_AV;
        const bool animated_worn = animated && group_bridge->mDrawable && group_bridge->mDrawable->getVObj().notNull()
                                   && group_bridge->mDrawable->getVObj()->isAttachment();
        const bool attachment = group_bridge
            && (group_part->mPartitionType == LLViewerRegion::PARTITION_AVATAR || animated_worn);
        std::vector<bool> rigged_buffers;
        LLViewerObject* bridge_object = attachment && group_bridge->mDrawable ? group_bridge->mDrawable->getVObj().get()
                                                                                         : nullptr;
        LLVOAvatar* wearer = bridge_object ? bridge_object->getAvatar() : nullptr;
        const bool wearer_hud = bridge_object && bridge_object->isHUDAttachment();
        std::unordered_map<LLUUID, std::string> texture_urls;
        auto note_url = [&](LLViewerTexture* texture)
        {
            LLViewerFetchedTexture* fetched = texture ? LLViewerTextureManager::staticCastToFetchedTexture(texture) : nullptr;
            if (fetched && !fetched->getUrl().empty())
            {
                texture_urls[fetched->getID()] = fetched->getUrl();
            }
        };

        auto add_texture = [&](std::vector<LLUUID>& list, const LLUUID& id)
        {
            if (id.notNull() && !cf::media_bridge::isMediaTexture(id) && std::find(list.begin(), list.end(), id) == list.end())
            {
                list.push_back(id);
            }
        };
        auto add_matrix = [&](const void* key, const LLMatrix4* model, const std::shared_ptr<const LLMatrix4>& texture,
                              LLDrawable* owner)
        {
            if (std::find(matrices.begin(), matrices.end(), key) != matrices.end())
            {
                return;
            }
            matrices.push_back(key);
            std::unique_ptr<BatchMatrix>& slot = mBatchMatrices[key];
            if (!slot)
            {
                slot = std::make_unique<BatchMatrix>();
                slot->model = model;
                slot->texture = texture;
                slot->owner = owner;
            }
            if (attachment && model)
            {
                slot->composed = true;
            }
            ++slot->refs;
        };

        std::unordered_map<const LLMatrix4*, LLDrawable*> owners;
        for (LLSpatialGroup::element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
        {
            LLDrawable* drawable = (LLDrawable*)(*i)->getDrawable();
            if (!drawable || drawable->isDead())
            {
                continue;
            }
            owners[&drawable->getWorldMatrix()] = drawable;
            owners[&drawable->getRenderMatrix()] = drawable;
            if (drawable->getRegion())
            {
                owners.emplace(&drawable->getRegion()->mRenderMatrix, nullptr);
            }
        }

        for (auto& entry : group->mDrawMap)
        {
            const U32 pass = entry.first;
            if (skipBatchPass(pass))
            {
                continue;
            }
            for (const LLPointer<LLDrawInfo>& info_ptr : entry.second)
            {
                LLDrawInfo* info = info_ptr.get();
                if (!info || info->mVertexBuffer.isNull())
                {
                    continue;
                }
                const bool rigged = info->mAvatar.notNull() && info->mSkinInfo.notNull();
                const U32 kind = rigged ? pass - 1 : pass;
                if (rigged ? !(attachment || animated)
                           : (!info->mModelMatrix || info->mAvatar.notNull() || info->mSkinInfo.notNull()))
                {
                    continue;
                }
                auto owner = rigged ? owners.end() : owners.find(info->mModelMatrix);
                if (!rigged && owner == owners.end())
                {
                    continue;
                }
                const LLVertexBuffer* buffer = info->mVertexBuffer.get();
                size_t b = std::find(buffers.begin(), buffers.end(), buffer) - buffers.begin();
                if (b == buffers.size())
                {
                    buffers.push_back(buffer);
                    ranges.emplace_back();
                    bump_ranges.emplace_back();
                    rigged_buffers.push_back(false);
                }
                if (rigged)
                {
                    rigged_buffers[b] = true;
                }
                cf_batch_range range{};
                range.index_start = info->mOffset;
                range.index_count = info->mCount;
                range.vertex_start = info->mStart;
                range.vertex_count = static_cast<U32>(info->mEnd) - info->mStart + 1;

                cf_batch_draw draw{};
                U64& buffer_id = mBatchBufferIds[buffer];
                if (buffer_id == 0)
                {
                    buffer_id = mNextBatchBufferId++;
                }
                draw.buffer_id = buffer_id;
                draw.range_index = static_cast<U32>(ranges[b].size());
                ranges[b].push_back(range);
                if (kind == LLRenderPass::PASS_BUMP)
                {
                    bump_ranges[b].push_back(range);
                }
                draw.pass = pass;
                if (rigged)
                {
                    draw.matrix_key = 0;
                    draw.flags |= CF_BATCH_DRAW_RIGGED;
                }
                else
                {
                    draw.matrix_key = batchKey(info->mModelMatrix);
                    add_matrix(info->mModelMatrix, info->mModelMatrix, nullptr, owner->second);
                }
                if (info->mTextureMatrix)
                {
                    draw.texture_matrix_key = batchKey(info->mTextureMatrix.get());
                    add_matrix(info->mTextureMatrix.get(), nullptr, info->mTextureMatrix, nullptr);
                }

                if (isGlowPass(kind))
                {
                    cf_batch_glow glow{};
                    glow.buffer_id = draw.buffer_id;
                    glow.matrix_key = draw.matrix_key;
                    glow.texture_matrix_key = draw.texture_matrix_key;
                    glow.range_index = draw.range_index;
                    glow.flags = rigged ? static_cast<U32>(CF_BATCH_GLOW_RIGGED) : 0u;
                    identityTransform(glow.emissive_transform);
                    std::vector<LLUUID> glow_textures;
                    if (const LLFetchedGLTFMaterial* pbr = info->mGLTFMaterial.get())
                    {
                        glow.flags |= CF_BATCH_GLOW_PBR;
                        glow.emissive[0] = pbr->mEmissiveColor.mV[VRED];
                        glow.emissive[1] = pbr->mEmissiveColor.mV[VGREEN];
                        glow.emissive[2] = pbr->mEmissiveColor.mV[VBLUE];
                        setPbrTransform(glow.emissive_transform, pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE]);
                        glow_textures.push_back(pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE]);
                    }
                    else if (info->mTextureList.size() > 1 && info->mMaterial.isNull())
                    {
                        const U32 count = llmin(static_cast<U32>(info->mTextureList.size()), static_cast<U32>(CF_BATCH_MAX_TEXTURES));
                        for (U32 k = 0; k < count; ++k)
                        {
                            LLViewerTexture* slot = info->mTextureList[k].notNull() ? info->mTextureList[k].get() : info->mTexture.get();
                            note_url(slot);
                            glow_textures.push_back(slot ? slot->getID() : LLUUID::null);
                        }
                    }
                    else
                    {
                        note_url(info->mTexture.get());
                        glow_textures.push_back(info->mTexture.notNull() ? info->mTexture->getID() : LLUUID::null);
                    }
                    glow.texture_count = static_cast<U32>(glow_textures.size());
                    appendBytes(glow_data, &glow, 1);
                    for (const LLUUID& id : glow_textures)
                    {
                        appendBytes(glow_data, id.mData, sizeof(id.mData));
                        add_texture(textures, id);
                    }
                    ++glow_count;
                    continue;
                }

                cf_object_face& face = draw.face;
                face.color[0] = face.color[1] = face.color[2] = face.color[3] = 1.f;
                identityTransform(face.transforms[0]);
                identityTransform(face.transforms[1]);
                identityTransform(face.transforms[2]);
                identityTransform(face.emissive_transform);
                face.normal_rotation[0] = 1.f;
                face.normal_rotation[2] = 1.f;
                const bool alpha_pool = isAlphaPoolPass(kind);
                if (kind == LLRenderPass::PASS_ALPHA && buffer->hasDataType(LLVertexBuffer::TYPE_EMISSIVE))
                {
                    draw.flags |= CF_BATCH_DRAW_EMISSIVE;
                }
                if (const LLFetchedGLTFMaterial* pbr = info->mGLTFMaterial.get())
                {
                    draw.flags |= CF_BATCH_DRAW_LINEAR_COLOR | CF_BATCH_DRAW_VERTEX_ALPHA;
                    face.flags = CF_FACE_PBR | (pbr->mDoubleSided ? static_cast<U32>(CF_FACE_DOUBLE_SIDED) : 0u);
                    LLUUID base_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR];
                    const LLUUID& normal_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL];
                    const LLUUID& orm_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_METALLIC_ROUGHNESS];
                    LLUUID emissive_id = pbr->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE];
                    if (attachment)
                    {
                        bool hidden = false;
                        U8 url_te = 0;
                        resolveBakeOnMesh(wearer, wearer_hud, base_id, url_te, hidden);
                        if (url_te)
                        {
                            texture_urls[base_id] = wearer->getImageURL(url_te, base_id);
                        }
                        url_te = 0;
                        resolveBakeOnMesh(wearer, wearer_hud, emissive_id, url_te, hidden);
                        if (url_te)
                        {
                            texture_urls[emissive_id] = wearer->getImageURL(url_te, emissive_id);
                        }
                    }
                    if (info->mTexture.notNull() && info->mTexture->getType() == LLViewerTexture::MEDIA_TEXTURE)
                    {
                        base_id = info->mTexture->getID();
                    }
                    std::memcpy(face.texture, base_id.mData, sizeof(face.texture));
                    std::memcpy(face.normal_map, normal_id.mData, sizeof(face.normal_map));
                    std::memcpy(face.specular_map, orm_id.mData, sizeof(face.specular_map));
                    std::memcpy(face.emissive_map, emissive_id.mData, sizeof(face.emissive_map));
                    add_texture(textures, base_id);
                    add_texture(textures, emissive_id);
                    add_texture(linear_textures, normal_id);
                    add_texture(linear_textures, orm_id);
                    setPbrTransform(face.transforms[0], pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR]);
                    setPbrTransform(face.transforms[1], pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL]);
                    setPbrTransform(face.transforms[2], pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_METALLIC_ROUGHNESS]);
                    setPbrTransform(face.emissive_transform, pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_EMISSIVE]);
                    setPbrNormalRotation(face.normal_rotation, pbr->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_NORMAL]);
                    face.emissive[0] = pbr->mEmissiveColor.mV[VRED];
                    face.emissive[1] = pbr->mEmissiveColor.mV[VGREEN];
                    face.emissive[2] = pbr->mEmissiveColor.mV[VBLUE];
                    face.metallic = pbr->mMetallicFactor;
                    face.roughness = pbr->mRoughnessFactor;
                    if (kind == LLRenderPass::PASS_ALPHA)
                    {
                        face.flags |= CF_FACE_ALPHA_BLEND;
                    }
                    else if (kind == LLRenderPass::PASS_GLTF_PBR_ALPHA_MASK)
                    {
                        face.flags |= CF_FACE_ALPHA_MASK;
                        face.alpha_cutoff = pbr->mAlphaCutoff;
                    }
                }
                else
                {
                    draw.flags |= alpha_pool ? static_cast<U32>(CF_BATCH_DRAW_VERTEX_ALPHA) : 0u;
                    const LLUUID texture_id = info->mTexture.notNull() ? info->mTexture->getID() : LLUUID::null;
                    const LLUUID normal_id = info->mNormalMap.notNull() ? info->mNormalMap->getID() : LLUUID::null;
                    const LLUUID specular_id = info->mSpecularMap.notNull() ? info->mSpecularMap->getID() : LLUUID::null;
                    std::memcpy(face.texture, texture_id.mData, sizeof(face.texture));
                    std::memcpy(face.normal_map, normal_id.mData, sizeof(face.normal_map));
                    std::memcpy(face.specular_map, specular_id.mData, sizeof(face.specular_map));
                    note_url(info->mTexture.get());
                    add_texture(textures, texture_id);
                    add_texture(textures, specular_id);
                    add_texture(linear_textures, normal_id);
                    if (info->mTextureList.size() > 1 && info->mMaterial.isNull())
                    {
                        const U32 count = llmin(static_cast<U32>(info->mTextureList.size()), static_cast<U32>(CF_BATCH_MAX_TEXTURES));
                        draw.texture_count = count;
                        for (U32 k = 0; k < count; ++k)
                        {
                            LLViewerTexture* slot = info->mTextureList[k].notNull() ? info->mTextureList[k].get() : info->mTexture.get();
                            const LLUUID id = slot ? slot->getID() : LLUUID::null;
                            note_url(slot);
                            std::memcpy(draw.texture_list[k], id.mData, sizeof(draw.texture_list[k]));
                            add_texture(textures, id);
                        }
                    }
                    if (info->mFullbright)
                    {
                        face.flags |= CF_FACE_FULLBRIGHT;
                    }
                    bool shaded = true;
                    if (kind == LLRenderPass::PASS_ALPHA)
                    {
                        face.flags |= CF_FACE_ALPHA_BLEND;
                        face.alpha_cutoff = BLEND_DISCARD;
                        shaded = info->mMaterial.notNull();
                    }
                    else if (isMaskPass(kind))
                    {
                        face.flags |= CF_FACE_ALPHA_MASK;
                        face.alpha_cutoff = info->mAlphaMaskCutoff;
                        shaded = info->mMaterial.notNull();
                    }
                    else if (isEmissivePass(kind))
                    {
                        face.flags |= CF_FACE_EMISSIVE_MASK;
                    }
                    if (kind == LLRenderPass::PASS_BUMP)
                    {
                        draw.flags |= CF_BATCH_DRAW_LEGACY_BUMP;
                        const LLUUID bump_id = mFetcher
                            ? mFetcher->bumpMap(bumpSource(info->mBump, texture_id), info->mBump, normalMapScale())
                            : LLUUID::null;
                        std::memcpy(face.normal_map, bump_id.mData, sizeof(face.normal_map));
                        std::memset(face.specular_map, 0, sizeof(face.specular_map));
                        add_texture(linear_textures, bump_id);
                        const F32 shiny = SHINY_LEVEL[info->mShiny & 3];
                        for (S32 c = 0; c < 3; ++c)
                        {
                            face.specular[c] = srgbToLinear(shiny);
                        }
                        face.glossiness = shiny;
                        face.specular[3] = shiny;
                    }
                    else if (shaded)
                    {
                        if (info->mSpecularMap.notNull())
                        {
                            for (S32 c = 0; c < 3; ++c)
                            {
                                face.specular[c] = srgbToLinear(info->mSpecColor.mV[c]);
                            }
                            face.glossiness = info->mSpecColor.mV[3];
                            face.specular[3] = info->mEnvIntensity;
                        }
                        else
                        {
                            const F32 shiny = SHINY_LEVEL[info->mShiny & 3];
                            for (S32 c = 0; c < 3; ++c)
                            {
                                face.specular[c] = srgbToLinear(shiny);
                            }
                            face.glossiness = shiny;
                            face.specular[3] = shiny;
                        }
                    }
                }
                if (!(face.flags & (CF_FACE_ALPHA_BLEND | CF_FACE_ALPHA_MASK)))
                {
                    const U32 sides = (face.flags & CF_FACE_PBR) && (face.flags & CF_FACE_DOUBLE_SIDED) ? 2u : 1u;
                    shadow_sets[std::make_tuple(b, draw.matrix_key, sides)].push_back(draws.size());
                }
                draws.push_back(draw);
            }
        }

        std::vector<std::vector<std::vector<U32>>> shadow_runs(buffers.size());
        for (const auto& set : shadow_sets)
        {
            const std::vector<size_t>& members = set.second;
            if (members.size() < 2)
            {
                continue;
            }
            const size_t b = std::get<0>(set.first);
            std::vector<U32> sources;
            sources.reserve(members.size());
            for (size_t d : members)
            {
                draws[d].flags |= CF_BATCH_DRAW_NO_SHADOW;
                sources.push_back(draws[d].range_index);
            }
            cf_batch_draw caster{};
            caster.buffer_id = draws[members.front()].buffer_id;
            caster.range_index = static_cast<U32>(ranges[b].size());
            ranges[b].push_back(cf_batch_range{});
            shadow_runs[b].push_back(std::move(sources));
            caster.pass = LLRenderPass::PASS_SIMPLE;
            caster.matrix_key = std::get<1>(set.first);
            caster.flags = CF_BATCH_DRAW_SHADOW_ONLY | (rigged_buffers[b] ? static_cast<U32>(CF_BATCH_DRAW_RIGGED) : 0u);
            cf_object_face& face = caster.face;
            face.color[0] = face.color[1] = face.color[2] = face.color[3] = 1.f;
            identityTransform(face.transforms[0]);
            identityTransform(face.transforms[1]);
            identityTransform(face.transforms[2]);
            identityTransform(face.emissive_transform);
            face.normal_rotation[0] = 1.f;
            face.normal_rotation[2] = 1.f;
            if (std::get<2>(set.first) == 2)
            {
                face.flags = CF_FACE_PBR | CF_FACE_DOUBLE_SIDED;
            }
            draws.push_back(caster);
        }

        std::vector<std::vector<SkinSpan>> skin_spans(buffers.size());
        for (LLSpatialGroup::element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
        {
            LLDrawable* drawable = (LLDrawable*)(*i)->getDrawable();
            if (!drawable || drawable->isDead())
            {
                continue;
            }
            for (S32 f = 0; f < drawable->getNumFaces(); ++f)
            {
                LLFace* face = drawable->getFace(f);
                if (!face || !face->isState(LLFace::RIGGED) || face->mSkinInfo.isNull() || face->getVertexBuffer() == nullptr)
                {
                    continue;
                }
                const size_t b = std::find(buffers.begin(), buffers.end(), face->getVertexBuffer()) - buffers.begin();
                if (b == buffers.size() || !rigged_buffers[b])
                {
                    continue;
                }
                const Skin* skin = skinFor(face->mSkinInfo.get());
                sendSkin(skin);
                skin_spans[b].push_back(SkinSpan{ static_cast<U32>(face->getGeomIndex()), static_cast<U32>(face->getGeomCount()), skin });
            }
        }

        std::vector<FlexBuffer> flex;
        collectFlex(group, buffers, flex);
        for (size_t b = 0; b < buffers.size(); ++b)
        {
            emitBatchBuffer(buffers[b], mBatchBufferIds[buffers[b]], ranges[b], shadow_runs[b], skin_spans[b], &flex[b],
                            bump_ranges[b]);
        }

        Event event;
        event.type = CF_EVENT_BATCH_GROUP;
        cf_batch_group header{};
        header.group_id = batch.id;
        header.draw_count = static_cast<S32>(draws.size());
        header.glow_count = glow_count;
        LLSpatialBridge* bridge = group_bridge;
        header.flags = bridge ? ((attachment ? static_cast<U32>(CF_BATCH_GROUP_ATTACHMENT) : 0u)
                                 | (animated ? static_cast<U32>(CF_BATCH_GROUP_ANIMATED) : 0u))
                              : static_cast<U32>(CF_BATCH_GROUP_STATIC);
        if (bridge && bridge->mDrawable)
        {
            const LLMatrix4* frame = &bridge->mDrawable->getRenderMatrix();
            header.matrix_key = batchKey(frame);
            add_matrix(frame, frame, nullptr, bridge->mDrawable);
        }
        const LLVector4a* bounds = group->getObjectBounds();
        header.bounds_center[0] = bounds[0][0];
        header.bounds_center[1] = bounds[0][2];
        header.bounds_center[2] = bounds[0][1];
        header.bounds_radius = bounds[1].getLength3().getF32();
        appendBytes(event.data, &header, 1);
        appendBytes(event.data, draws.data(), draws.size());
        event.data.insert(event.data.end(), glow_data.begin(), glow_data.end());
        events().push(std::move(event));

        {
            std::vector<cf_batch_pick_span> spans;
            for (LLSpatialGroup::element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
            {
                LLDrawable* drawable = (LLDrawable*)(*i)->getDrawable();
                if (!drawable || drawable->isDead())
                {
                    continue;
                }
                LLViewerObject* vobj = drawable->getVObj().get();
                const uint64_t key = cf::objectKey(vobj);
                if (key == 0)
                {
                    continue;
                }
                const U32 flags = vobj->isAttachment() ? static_cast<U32>(CF_BATCH_PICK_ATTACHMENT) : 0u;
                for (S32 f = 0; f < drawable->getNumFaces(); ++f)
                {
                    LLFace* face = drawable->getFace(f);
                    if (!face || face->getVertexBuffer() == nullptr || face->getGeomCount() == 0)
                    {
                        continue;
                    }
                    auto id = mBatchBufferIds.find(face->getVertexBuffer());
                    if (id == mBatchBufferIds.end())
                    {
                        continue;
                    }
                    cf_batch_pick_span span{};
                    span.buffer_id = id->second;
                    span.object_key = key;
                    span.vertex_start = static_cast<U32>(face->getGeomIndex());
                    span.vertex_count = static_cast<U32>(face->getGeomCount());
                    span.face = face->getTEOffset();
                    span.flags = flags | (face->isState(LLFace::RIGGED) ? static_cast<U32>(CF_BATCH_PICK_RIGGED) : 0u);
                    spans.push_back(span);
                }
            }
            Event pick;
            pick.type = CF_EVENT_BATCH_PICK;
            cf_batch_pick pick_header{};
            pick_header.group_id = batch.id;
            pick_header.count = static_cast<S32>(spans.size());
            appendBytes(pick.data, &pick_header, 1);
            appendBytes(pick.data, spans.data(), spans.size());
            events().push(std::move(pick));
        }

        if (mFetcher)
        {
            for (const LLUUID& id : textures)
            {
                auto url = texture_urls.find(id);
                if (url != texture_urls.end())
                {
                    mFetcher->acquire(id, url->second);
                }
                else
                {
                    mFetcher->acquire(id);
                }
            }
            for (const LLUUID& id : linear_textures)
            {
                mFetcher->acquireLinear(id);
            }
        }
        for (const LLUUID& id : textures)
        {
            mBatchTextureGroups[id].insert(group);
        }
        BatchGroup old;
        old.textures = std::move(batch.textures);
        old.linearTextures = std::move(batch.linearTextures);
        old.matrices = std::move(batch.matrices);
        batch.textures = std::move(textures);
        batch.linearTextures = std::move(linear_textures);
        batch.matrices = std::move(matrices);
        batch.buffers = std::move(buffers);
        batch.ranges = std::move(ranges);
        batch.bumpRanges = std::move(bump_ranges);
        batch.shadowRuns = std::move(shadow_runs);
        batch.skinSpans = std::move(skin_spans);
        batch.flex = std::move(flex);
        batch.sent = true;
        releaseBatchRefs(group, old);
        for (const LLUUID& id : batch.textures)
        {
            mBatchTextureGroups[id].insert(group);
        }
    }

    void RenderEmitter::emitBatchMatrices()
    {
        Event event;
        event.type = CF_EVENT_BATCH_MATRICES;
        S32 count = 0;
        appendBytes(event.data, &count, 1);
        for (auto& entry : mBatchMatrices)
        {
            BatchMatrix& matrix = *entry.second;
            const LLMatrix4* m = matrix.texture ? matrix.texture.get() : matrix.model;
            if (!m || matrix.composed)
            {
                continue;
            }
            cf_batch_matrix record{};
            record.key = batchKey(entry.first);
            if (matrix.texture)
            {
                record.kind = CF_BATCH_MATRIX_TEXTURE;
                textureMatrixTransform(*m, record.texture);
            }
            else
            {
                record.kind = CF_BATCH_MATRIX_MODEL;
                modelMatrix(*m, record.object_to_world, record.world_to_object);
                LLDrawable* owner = matrix.owner.get();
                LLViewerObject* vobj = owner && !owner->isDead() && owner->isActive() ? owner->getVObj().get() : nullptr;
                if (vobj)
                {
                    LLVector3 velocity, acceleration, angular_velocity;
                    LLViewerObject* root = vobj->getRootEdit();
                    interpolationTerms(root, velocity, acceleration, angular_velocity);
                    LLVector3 child_spin;
                    if (owner->isState(LLDrawable::ANIMATED_CHILD) && root != vobj && root->mDrawable.notNull()
                        && velocity.isExactlyZero() && acceleration.isExactlyZero() && angular_velocity.isExactlyZero())
                    {
                        LLVector3 v, a;
                        interpolationTerms(vobj, v, a, child_spin);
                        if (child_spin.magVecSquared() > 0.00001f)
                        {
                            const F32 dilation = vobj->getRegion() ? vobj->getRegion()->getTimeDilation() : 1.f;
                            child_spin = angularToUnity(vobj->getAngularVelocity() * root->getRenderRotation())
                                       * dilation;
                        }
                        else
                        {
                            child_spin.setZero();
                        }
                    }
                    if (!child_spin.isExactlyZero())
                    {
                        record.flags = CF_BATCH_MATRIX_SPIN;
                        put(record.angular_velocity, child_spin);
                        const LLQuaternion base = vobj->getRotation() * ~(vobj->*ViewerObjectSpin::member());
                        const LLVector3 root_position = root->getRenderPosition();
                        const LLQuaternion root_rotation = root->getRenderRotation();
                        const bool same = matrix.sent && (matrix.last.flags & CF_BATCH_MATRIX_SPIN) != 0
                                       && nearlyEqual(matrix.spinOmega, child_spin, 1e-4f)
                                       && nearlyEqual(matrix.spinPosition, vobj->getPosition(), 1e-4f)
                                       && nearlyEqual(matrix.spinScale, vobj->getScale(), 1e-4f)
                                       && nearlyEqual(matrix.spinRootPosition, root_position, 1e-4f)
                                       && nearlyEqual(matrix.spinBase, base)
                                       && nearlyEqual(matrix.spinRootRotation, root_rotation);
                        if (same)
                        {
                            continue;
                        }
                        matrix.spinOmega = child_spin;
                        matrix.spinPosition = vobj->getPosition();
                        matrix.spinScale = vobj->getScale();
                        matrix.spinRootPosition = root_position;
                        matrix.spinRootRotation = root_rotation;
                        matrix.spinBase = base;
                    }
                    else
                    {
                        put(record.velocity, velocity);
                        put(record.acceleration, acceleration);
                        put(record.angular_velocity, angular_velocity);
                    }
                }
            }
            if (matrix.sent && std::memcmp(&record, &matrix.last, sizeof(record)) == 0)
            {
                continue;
            }
            matrix.last = record;
            matrix.sent = true;
            appendBytes(event.data, &record, 1);
            ++count;
        }
        if (count > 0)
        {
            std::memcpy(event.data.data(), &count, sizeof(count));
            events().push(std::move(event));
        }
    }


    namespace
    {
        struct ViewerObjectMotionTimes : LLViewerObject
        {
            static F64Seconds LLViewerObject::* lastInterp() { return &ViewerObjectMotionTimes::mLastInterpUpdateSecs; }
            static F64Seconds LLViewerObject::* lastMessage() { return &ViewerObjectMotionTimes::mLastMessageUpdateSecs; }
        };

        void motionPut(float (&out)[3], const LLVector3& v)
        {
            out[0] = v.mV[VX];
            out[1] = v.mV[VY];
            out[2] = v.mV[VZ];
        }

        void motionPut(float (&out)[4], const LLQuaternion& q)
        {
            out[0] = q.mQ[VX];
            out[1] = q.mQ[VY];
            out[2] = q.mQ[VZ];
            out[3] = q.mQ[VW];
        }

        cf_object_motion motionRecord(LLViewerObject* object, LLDrawable* drawable, U64 key, F64 frame_time, F64 clock)
        {
            cf_object_motion record{};
            record.key = key;
            LLViewerRegion* region = object->getRegion();
            record.region_handle = region ? region->getHandle() : 0;
            record.last_interp_time = clock + ((object->*ViewerObjectMotionTimes::lastInterp()).value() - frame_time);
            record.last_message_time = clock + ((object->*ViewerObjectMotionTimes::lastMessage()).value() - frame_time);
            const bool child = object->getParent() != nullptr;
            motionPut(record.position, child ? object->getPosition() : object->getPositionRegion());
            motionPut(record.rotation, object->getRotation());
            motionPut(record.velocity, object->getVelocity());
            motionPut(record.acceleration, object->getAcceleration());
            motionPut(record.angular_velocity, object->getAngularVelocity());
            motionPut(record.scale, object->getScale());
            U32 flags = 0;
            if (object->*ViewerObjectStatic::member())
            {
                flags |= CF_MOTION_STATIC;
            }
            if (object->isSelected())
            {
                flags |= CF_MOTION_SELECTED;
            }
            if (object->isAttachment())
            {
                flags |= CF_MOTION_ATTACHMENT;
            }
            if (object->getPCode() == LL_PCODE_VOLUME)
            {
                flags |= CF_MOTION_VOLUME;
            }
            if (object->isAvatar())
            {
                flags |= CF_MOTION_AVATAR;
                if (static_cast<LLVOAvatar*>(object)->isSelf())
                {
                    flags |= CF_MOTION_SELF;
                }
            }
            if (child)
            {
                flags |= CF_MOTION_CHILD;
            }
            if (object->flagUsePhysics())
            {
                flags |= CF_MOTION_PHYSICAL;
            }
            if (drawable && drawable->getGeneration() == -1)
            {
                flags |= CF_MOTION_NEW;
            }
            record.flags = flags;
            if (drawable)
            {
                motionPut(record.render_position, drawable->mXform.getPosition());
                motionPut(record.render_rotation, drawable->mXform.getRotation());
            }
            else
            {
                motionPut(record.render_position, child ? object->getPosition() : object->getPositionAgent());
                motionPut(record.render_rotation, object->getRotation());
            }
            return record;
        }

        bool motionChanged(const cf_object_motion& last, const cf_object_motion& next)
        {
            const U32 stable = ~static_cast<U32>(CF_MOTION_NEW);
            if (last.last_message_time != next.last_message_time || last.region_handle != next.region_handle
                || (last.flags & stable) != (next.flags & stable))
            {
                return true;
            }
            if (next.flags & (CF_MOTION_SELECTED | CF_MOTION_CHILD))
            {
                return std::memcmp(last.position, next.position, sizeof(next.position)) != 0
                    || std::memcmp(last.rotation, next.rotation, sizeof(next.rotation)) != 0;
            }
            return false;
        }

        void pushRecords(S32 type, const std::vector<U8>& records, S32 count)
        {
            if (count <= 0)
            {
                return;
            }
            Event event;
            event.type = type;
            event.data.resize(sizeof(S32) + records.size());
            std::memcpy(event.data.data(), &count, sizeof(count));
            std::memcpy(event.data.data() + sizeof(count), records.data(), records.size());
            events().push(std::move(event));
        }
    }

    U64 RenderEmitter::motionKey(LLViewerObject* object) const
    {
        if (!object || object->isDead() || object->mDrawable.isNull())
        {
            return 0;
        }
        if (object->isAvatar())
        {
            auto it = mItems.find(object->mDrawable.get());
            return (it != mItems.end() && it->second->isAvatar && it->second->shown) ? it->second->objectId : 0;
        }
        LLDrawable* root = object->mDrawable.get();
        while (root && !root->isRoot() && root->getParent())
        {
            root = root->getParent();
        }
        if (!root || root->isDead() || !root->isActive())
        {
            return 0;
        }
        return batchKey(&root->getWorldMatrix());
    }

    namespace
    {
        U64 sSelectionSent = 0;
        bool sSelectionAny = false;

        void hashBytes(U64& h, const void* data, size_t size)
        {
            const U8* p = static_cast<const U8*>(data);
            for (size_t i = 0; i < size; ++i)
            {
                h = (h ^ p[i]) * 1099511628211ULL;
            }
        }

        bool selectionPrim(LLViewerObject* object)
        {
            return object && !object->isDead() && !object->isAvatar() && object->getPCode() == LL_PCODE_VOLUME
                && object->mDrawable.notNull() && !object->mDrawable->isDead() && object->getVolume();
        }

        const LLVolume* selectionVolume(LLVOVolume* vobj, bool& agent_space)
        {
            agent_space = false;
            if (vobj->mDrawable->isState(LLDrawable::RIGGED))
            {
                vobj->updateRiggedVolume(true);
                agent_space = true;
                return vobj->getRiggedVolume();
            }
            return vobj->getVolume();
        }

        void emitSelectionMesh()
        {
            constexpr U32 MaxIndices = 3u * 1024u * 1024u;
            LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getSelection();
            U64 hash = 1469598103934665603ULL;
            bool any = false;
            const bool te_mode = LLSelectMgr::getInstance()->getTEMode();
            hashBytes(hash, &te_mode, sizeof(te_mode));
            for (LLObjectSelection::iterator it = selection->begin(); it != selection->end(); ++it)
            {
                LLViewerObject* object = (*it)->getObject();
                if (!selectionPrim(object))
                {
                    continue;
                }
                any = true;
                if (te_mode)
                {
                    for (S32 te = 0; te < object->getNumTEs(); ++te)
                    {
                        const bool selected = (*it)->isTESelected(te);
                        hashBytes(hash, &selected, sizeof(selected));
                    }
                }
                const LLUUID& id = object->getID();
                hashBytes(hash, id.mData, sizeof(id.mData));
                const LLVector3 position = object->getRenderPosition();
                const LLQuaternion rotation = object->getRenderRotation();
                hashBytes(hash, position.mV, sizeof(position.mV));
                hashBytes(hash, rotation.mQ, sizeof(rotation.mQ));
                const bool root = object->isRootEdit();
                hashBytes(hash, &root, sizeof(root));
                const LLVector3 scale = object->getScale();
                hashBytes(hash, scale.mV, sizeof(scale.mV));
                const LLVolume* volume = object->getVolume();
                hashBytes(hash, &volume, sizeof(volume));
                const S32 faces = volume->getNumVolumeFaces();
                hashBytes(hash, &faces, sizeof(faces));
                if (object->mDrawable->isState(LLDrawable::RIGGED))
                {
                    const U32 frame = LLFrameTimer::getFrameCount();
                    hashBytes(hash, &frame, sizeof(frame));
                }
            }
            LLObjectSelectionHandle highlighted = LLSelectMgr::getInstance()->getHighlightedObjects();
            const bool subtracting = gKeyboard && gKeyboard->currentMask(true) == MASK_CONTROL;
            auto highlightDrawn = [subtracting](LLViewerObject* object)
            {
                return selectionPrim(object) && (subtracting || !object->isSelected());
            };
            for (LLObjectSelection::iterator it = highlighted->begin(); it != highlighted->end(); ++it)
            {
                LLViewerObject* object = (*it)->getObject();
                if (!highlightDrawn(object))
                {
                    continue;
                }
                any = true;
                const LLUUID& id = object->getID();
                hashBytes(hash, id.mData, sizeof(id.mData));
                const LLVector3 position = object->getRenderPosition();
                const LLQuaternion rotation = object->getRenderRotation();
                hashBytes(hash, position.mV, sizeof(position.mV));
                hashBytes(hash, rotation.mQ, sizeof(rotation.mQ));
                const bool root = object->isRoot();
                hashBytes(hash, &root, sizeof(root));
                const LLVolume* volume = object->getVolume();
                hashBytes(hash, &volume, sizeof(volume));
            }
            hashBytes(hash, &subtracting, sizeof(subtracting));
            const LLUUID focus_id = LLViewerMediaFocus::getInstance()->getFocusedObjectID();
            bool media_focus = focus_id.notNull();
            for (LLObjectSelection::iterator it = selection->begin(); media_focus && it != selection->end(); ++it)
            {
                LLViewerObject* object = (*it)->getObject();
                if (selectionPrim(object) && object->getID() != focus_id)
                {
                    media_focus = false;
                }
            }
            hashBytes(hash, &media_focus, sizeof(media_focus));
            if (any == sSelectionAny && (!any || hash == sSelectionSent))
            {
                return;
            }
            sSelectionAny = any;
            sSelectionSent = hash;

            std::vector<F32> positions;
            std::vector<U32> indices;
            U32 rootIndices = 0;
            for (int pass = 0; pass < 2; ++pass)
            for (LLObjectSelection::iterator it = selection->begin(); any && it != selection->end(); ++it)
            {
                LLViewerObject* object = (*it)->getObject();
                if (!selectionPrim(object) || (object->isRootEdit() ? 1 : 0) == pass)
                {
                    continue;
                }
                LLVOVolume* vobj = static_cast<LLVOVolume*>(object);
                bool agent_space = false;
                const LLVolume* volume = selectionVolume(vobj, agent_space);
                if (!volume)
                {
                    continue;
                }
                for (S32 f = 0; f < volume->getNumVolumeFaces(); ++f)
                {
                    if (te_mode && !(*it)->isTESelected(f))
                    {
                        continue;
                    }
                    const LLVolumeFace& face = volume->getVolumeFace(f);
                    if (face.mNumVertices <= 0 || face.mNumIndices <= 0 || !face.mPositions || !face.mIndices
                        || indices.size() + face.mNumIndices > MaxIndices)
                    {
                        continue;
                    }
                    const U32 base = static_cast<U32>(positions.size() / 3);
                    for (S32 v = 0; v < face.mNumVertices; ++v)
                    {
                        const F32* p = face.mPositions[v].getF32ptr();
                        const LLVector3 agent = agent_space ? LLVector3(p[0], p[1], p[2])
                                                            : vobj->volumePositionToAgent(LLVector3(p[0], p[1], p[2]));
                        positions.push_back(agent.mV[VX]);
                        positions.push_back(agent.mV[VZ]);
                        positions.push_back(agent.mV[VY]);
                    }
                    for (S32 i = 0; i < face.mNumIndices; ++i)
                    {
                        indices.push_back(base + face.mIndices[i]);
                    }
                }
                if (pass == 0)
                {
                    rootIndices = static_cast<U32>(indices.size());
                }
            }

            const U32 selectionIndices = static_cast<U32>(indices.size());
            U32 highlightRootIndices = 0;
            for (int pass = 0; pass < 2; ++pass)
            for (LLObjectSelection::iterator it = highlighted->begin(); any && it != highlighted->end(); ++it)
            {
                LLViewerObject* object = (*it)->getObject();
                if (!highlightDrawn(object) || (object->isRoot() ? 1 : 0) == pass)
                {
                    continue;
                }
                LLVOVolume* vobj = static_cast<LLVOVolume*>(object);
                bool agent_space = false;
                const LLVolume* volume = selectionVolume(vobj, agent_space);
                if (!volume)
                {
                    continue;
                }
                for (S32 f = 0; f < volume->getNumVolumeFaces(); ++f)
                {
                    const LLVolumeFace& face = volume->getVolumeFace(f);
                    if (face.mNumVertices <= 0 || face.mNumIndices <= 0 || !face.mPositions || !face.mIndices
                        || indices.size() + face.mNumIndices > MaxIndices)
                    {
                        continue;
                    }
                    const U32 base = static_cast<U32>(positions.size() / 3);
                    for (S32 v = 0; v < face.mNumVertices; ++v)
                    {
                        const F32* p = face.mPositions[v].getF32ptr();
                        const LLVector3 agent = agent_space ? LLVector3(p[0], p[1], p[2])
                                                            : vobj->volumePositionToAgent(LLVector3(p[0], p[1], p[2]));
                        positions.push_back(agent.mV[VX]);
                        positions.push_back(agent.mV[VZ]);
                        positions.push_back(agent.mV[VY]);
                    }
                    for (S32 i = 0; i < face.mNumIndices; ++i)
                    {
                        indices.push_back(base + face.mIndices[i]);
                    }
                }
                if (pass == 0)
                {
                    highlightRootIndices = static_cast<U32>(indices.size()) - selectionIndices;
                }
            }

            const U32 counts[6] = { static_cast<U32>(positions.size() / 3), static_cast<U32>(indices.size()), rootIndices,
                                    selectionIndices, highlightRootIndices,
                                    (subtracting ? 1u : 0u) | (media_focus ? 2u : 0u) };
            Event event;
            event.type = CF_EVENT_SELECTION_MESH;
            event.data.resize(sizeof(counts) + positions.size() * sizeof(F32) + indices.size() * sizeof(U32));
            U8* out = reinterpret_cast<U8*>(event.data.data());
            std::memcpy(out, counts, sizeof(counts));
            out += sizeof(counts);
            if (!positions.empty())
            {
                std::memcpy(out, positions.data(), positions.size() * sizeof(F32));
                out += positions.size() * sizeof(F32);
            }
            if (!indices.empty())
            {
                std::memcpy(out, indices.data(), indices.size() * sizeof(U32));
            }
            events().push(std::move(event));
        }
    }

    void RenderEmitter::emitMotion()
    {
        emitSelectionMesh();

        const F64 frame_time = LLFrameTimer::getElapsedSeconds().value();
        const F64 clock = mFrameClock;

        std::unordered_map<U64, cf_object_motion> sent;
        sent.reserve(mMotionSent.size());
        std::vector<U8> objects;
        S32 object_count = 0;
        auto offer = [&](const cf_object_motion& record)
        {
            auto it = mMotionSent.find(record.key);
            if (it == mMotionSent.end() || motionChanged(it->second, record))
            {
                appendBytes(objects, &record, 1);
                ++object_count;
                sent[record.key] = record;
            }
            else
            {
                sent[record.key] = it->second;
            }
        };

        for (auto& entry : mBatchMatrices)
        {
            BatchMatrix& matrix = *entry.second;
            if (matrix.texture || matrix.composed || !matrix.model)
            {
                continue;
            }
            LLDrawable* root = matrix.owner.get();
            while (root && !root->isRoot() && root->getParent())
            {
                root = root->getParent();
            }
            if (!root || root->isDead() || !root->isActive() || matrix.model != &root->getWorldMatrix())
            {
                continue;
            }
            LLViewerObject* object = root->getVObj().get();
            if (!object || object->isDead() || object->isAvatar())
            {
                continue;
            }
            offer(motionRecord(object, root, batchKey(entry.first), frame_time, clock));
        }

        std::unordered_map<U64, cf_avatar_root> roots_sent;
        std::vector<U8> roots;
        S32 root_count = 0;
        for (auto& entry : mItems)
        {
            Item& item = *entry.second;
            if (!item.isAvatar || !item.shown || !item.drawable || item.objectId == 0)
            {
                continue;
            }
            LLVOAvatar* avatar = dynamic_cast<LLVOAvatar*>(item.drawable->getVObj().get());
            if (!avatar || avatar->isDead())
            {
                continue;
            }
            const U64 id = item.objectId;
            offer(motionRecord(avatar, item.drawable, id, frame_time, clock));

            cf_avatar_root root{};
            root.avatar_id = id;
            U32 flags = 0;
            if (avatar->isSitting())
            {
                flags |= CF_AVATAR_ROOT_SITTING;
            }
            LLViewerObject* seat = (LLViewerObject*)avatar->getParent();
            if (seat)
            {
                flags |= CF_AVATAR_ROOT_ON_OBJECT;
            }
            if (avatar->isMotionActive(ANIM_AGENT_SIT_GROUND_CONSTRAINED))
            {
                flags |= CF_AVATAR_ROOT_GROUND_SIT;
            }
            if (avatar->isAnyAnimationSignaled(AGENT_NO_ROTATE_ANIMS, NUM_AGENT_NO_ROTATE_ANIMS))
            {
                flags |= CF_AVATAR_ROOT_NO_ROTATE;
            }
            if (avatar->isAnyAnimationSignaled(&ANIM_AGENT_WALK, 1))
            {
                flags |= CF_AVATAR_ROOT_WALK;
            }
            if (avatar->mInAir)
            {
                flags |= CF_AVATAR_ROOT_IN_AIR;
            }
            if (avatar->isControlAvatar())
            {
                flags |= CF_AVATAR_ROOT_CONTROL;
            }
            if (avatar->isSelf())
            {
                if (gAgentCamera.cameraMouselook())
                {
                    flags |= CF_AVATAR_ROOT_MOUSELOOK;
                }
                if (gAgent.getFlying())
                {
                    flags |= CF_AVATAR_ROOT_FLYING;
                }
                motionPut(root.agent_at, gAgent.getAtAxis());
                motionPut(root.agent_up, gAgent.getReferenceUpVector());
                motionPut(root.camera_at, LLViewerCamera::getInstance()->getAtAxis());
            }
            root.flags = flags;
            root.update_period = avatar->getUpdatePeriod();
            root.id_byte = avatar->getID().mData[0];
            root.hover_weight = avatar->getVisualParamWeight(LLAvatarAppearanceDefines::AVATAR_HOVER);
            root.body_size_z = avatar->mBodySize.mV[VZ];
            root.pelvis_to_foot = avatar->getPelvisToFoot();
            F32 fixup = 0.f;
            root.pelvis_fixup = avatar->hasPelvisFixup(fixup) ? fixup : 0.f;
            if (avatar->getOverallAppearance() == LLVOAvatar::AOA_JELLYDOLL)
            {
                root.jelly_offset_z = -0.5f * (avatar->getScale()[VZ] - avatar->mBodySize.mV[VZ]);
            }
            motionPut(root.hover_offset, avatar->getHoverOffset());
            if (LLJoint* joint = avatar->getRootJoint())
            {
                motionPut(root.root_rotation, joint->getWorldRotation());
            }
            if (seat && seat->mDrawable.notNull())
            {
                LLDrawable* seat_drawable = seat->mDrawable;
                if (seat_drawable->isActive())
                {
                    root.seat_key = batchKey(&seat_drawable->getRenderMatrix());
                    if (seat_drawable->isRoot())
                    {
                        motionPut(root.seat_rotation, LLQuaternion::DEFAULT);
                    }
                    else
                    {
                        motionPut(root.seat_position, seat_drawable->mXform.getPosition());
                        motionPut(root.seat_rotation, seat_drawable->mXform.getRotation());
                    }
                }
                else
                {
                    motionPut(root.seat_position, seat_drawable->mXform.getWorldPosition());
                    motionPut(root.seat_rotation, seat_drawable->mXform.getWorldRotation());
                }
            }

            cf_avatar_root compare = root;
            std::memset(compare.root_rotation, 0, sizeof(compare.root_rotation));
            auto it = mAvatarRootSent.find(id);
            if (it == mAvatarRootSent.end() || std::memcmp(&it->second, &compare, sizeof(compare)) != 0)
            {
                appendBytes(roots, &root, 1);
                ++root_count;
            }
            roots_sent[id] = compare;
        }
        for (const auto& entry : mMotionSent)
        {
            if (sent.find(entry.first) == sent.end())
            {
                cf_object_motion removed{};
                removed.key = entry.first;
                removed.flags = CF_MOTION_REMOVED;
                appendBytes(objects, &removed, 1);
                ++object_count;
            }
        }
        mMotionSent.swap(sent);
        mAvatarRootSent.swap(roots_sent);
        pushRecords(CF_EVENT_OBJECT_MOTION, objects, object_count);
        pushRecords(CF_EVENT_AVATAR_ROOTS, roots, root_count);

        static LLCachedControl<bool> velocity_interpolate(gSavedSettings, "VelocityInterpolate");
        static LLCachedControl<F32> interpolation_time(gSavedSettings, "InterpolationTime");
        static LLCachedControl<F32> interpolation_phase_out(gSavedSettings, "InterpolationPhaseOut");
        static LLCachedControl<F32> region_crossing_time(gSavedSettings, "RegionCrossingInterpolationTime");
        static LLCachedControl<S32> region_crossing_fix(gSavedSettings, "FSExperimentalRegionCrossingMovementFix");
        static LLCachedControl<bool> no_fly_height_limit(gSavedSettings, "FSRemoveFlyHeightLimit");
        static LLCachedControl<bool> walk_backwards(gSavedSettings, "FSDisableTurningAroundWhenWalkingBackwards");
        static LLCachedControl<F32> rotate_slow(gSavedSettings, "AvatarRotateThresholdSlow", 60.0);
        static LLCachedControl<F32> rotate_fast(gSavedSettings, "AvatarRotateThresholdFast", 2.0);
        static LLCachedControl<F32> turn_speed(gSavedSettings, "FSAvatarTurnSpeed", 0.0f);

        F32 interp_time = (F32)interpolation_time;
        F32 phase_out_time = (F32)interpolation_phase_out;
        if (interp_time < 0.0 || phase_out_time < 0.0 || phase_out_time > interp_time)
        {
            interp_time = 3.0f;
            phase_out_time = 1.0f;
        }
        cf_motion_regions header{};
        LLViewerRegion* agent_region = gAgent.getRegion();
        header.agent_region = agent_region ? agent_region->getHandle() : 0;
        header.max_height = LLWorld::getInstance()->getRegionMaxHeight();
        header.phase_out_start = interp_time;
        header.phase_out_end = phase_out_time;
        header.region_crossing_time = llclamp(region_crossing_time(), 0.5f, 5.f);
        header.region_crossing_fix = region_crossing_fix;
        header.settings = (velocity_interpolate ? CF_MOTION_SETTING_VELOCITY_INTERPOLATE : 0u)
                        | (no_fly_height_limit ? CF_MOTION_SETTING_NO_FLY_HEIGHT_LIMIT : 0u)
                        | (walk_backwards ? CF_MOTION_SETTING_NO_TURN_BACKWARDS : 0u);
        header.rotate_threshold_slow = rotate_slow;
        header.rotate_threshold_fast = rotate_fast;
        header.turn_speed = turn_speed;

        std::vector<cf_motion_region> list;
        const F64Seconds message_time = LLMessageSystem::getMessageTimeSeconds();
        for (LLViewerRegion* region : LLWorld::getInstance()->getRegionList())
        {
            cf_motion_region entry{};
            entry.handle = region->getHandle();
            entry.width = region->getWidth();
            entry.time_dilation = region->getTimeDilation();
            LLCircuitData* circuit = gMessageSystem ? gMessageSystem->mCircuitInfo.findCircuit(region->getHost()) : nullptr;
            if (circuit)
            {
                const F64Seconds since_packet = message_time - circuit->getLastPacketInTime();
                entry.circuit_stale = (!circuit->isAlive() || circuit->isBlocked()
                                       || since_packet > (F64Seconds)interp_time) ? 1 : 0;
            }
            list.push_back(entry);
        }
        header.count = static_cast<S32>(list.size());
        std::vector<U8> bytes;
        appendBytes(bytes, &header, 1);
        if (!list.empty())
        {
            appendBytes(bytes, list.data(), list.size());
        }
        if (bytes != mMotionRegionsSent)
        {
            Event event;
            event.type = CF_EVENT_MOTION_REGIONS;
            event.data = bytes;
            events().push(std::move(event));
            mMotionRegionsSent.swap(bytes);
        }
    }

    void RenderEmitter::emitBatchVisible()
    {
        std::vector<U32> visible;
        LLCullResult* cull = LLPipeline::sCull;
        if (cull && !mBatchGroups.empty())
        {
            for (LLCullResult::sg_iterator i = cull->beginVisibleGroups(); i != cull->endVisibleGroups(); ++i)
            {
                LLSpatialGroup* group = *i;
                if (!group || group->isDead())
                {
                    continue;
                }
                if ((LLPipeline::sUseOcclusion && group->isOcclusionState(LLSpatialGroup::OCCLUDED)) ||
                    (LLPipeline::RenderAutoHideSurfaceAreaLimit > 0.f &&
                     group->mSurfaceArea > LLPipeline::RenderAutoHideSurfaceAreaLimit * llmax(group->mObjectBoxSize, 10.f)))
                {
                    continue;
                }
                auto it = mBatchGroups.find(group);
                if (it != mBatchGroups.end() && it->second->sent && batchGroupLive(group))
                {
                    visible.push_back(it->second->id);
                }
            }
        }
        std::sort(visible.begin(), visible.end());
        visible.erase(std::unique(visible.begin(), visible.end()), visible.end());
        if (visible == mLastBatchVisible)
        {
            return;
        }
        Event event;
        event.type = CF_EVENT_BATCH_VISIBLE;
        const S32 count = static_cast<S32>(visible.size());
        appendBytes(event.data, &count, 1);
        appendBytes(event.data, visible.data(), visible.size());
        events().push(std::move(event));
        mLastBatchVisible = std::move(visible);
    }

    void RenderEmitter::flushBatches()
    {
        for (auto& entry : mBatchGroups)
        {
            LLSpatialGroup* group = entry.first;
            BatchGroup& batch = *entry.second;
            if (!batchGroupLive(group))
            {
                if (batch.sent)
                {
                    mReleasedBatchGroups.push_back(batch.id);
                    batch.sent = false;
                }
                releaseBatchRefs(group, batch);
                batch.buffers.clear();
                batch.ranges.clear();
                batch.shadowRuns.clear();
                batch.skinSpans.clear();
                batch.flex.clear();
                batch.rebuilt = false;
                batch.meshDirty = false;
                continue;
            }
            std::vector<FlexBuffer> flex;
            if (!batch.rebuilt && batch.meshDirty && batch.sent)
            {
                collectFlex(group, batch.buffers, flex);
                for (size_t b = 0; b < flex.size(); ++b)
                {
                    if (b >= batch.flex.size() || flex[b].flexi != batch.flex[b].flexi)
                    {
                        batch.rebuilt = true;
                    }
                }
            }
            if (batch.rebuilt)
            {
                emitBatchGroup(group, batch);
            }
            else if (batch.meshDirty && batch.sent)
            {
                batch.flex = std::move(flex);
                for (size_t b = 0; b < batch.buffers.size(); ++b)
                {
                    auto it = mBatchBufferIds.find(batch.buffers[b]);
                    if (it != mBatchBufferIds.end())
                    {
                        static const std::vector<std::vector<U32>> no_runs;
                        static const std::vector<SkinSpan> no_skins;
                        static const std::vector<cf_batch_range> no_bumps;
                        emitBatchBuffer(batch.buffers[b], it->second, batch.ranges[b],
                                        b < batch.shadowRuns.size() ? batch.shadowRuns[b] : no_runs,
                                        b < batch.skinSpans.size() ? batch.skinSpans[b] : no_skins, &batch.flex[b],
                                        b < batch.bumpRanges.size() ? batch.bumpRanges[b] : no_bumps);
                    }
                }
            }
            batch.rebuilt = false;
            batch.meshDirty = false;
        }
        emitBatchMatrices();
        emitBatchVisible();

        auto push_ids = [](U32 type, const auto& ids)
        {
            if (ids.empty())
            {
                return;
            }
            Event event;
            event.type = type;
            const S32 count = static_cast<S32>(ids.size());
            appendBytes(event.data, &count, 1);
            appendBytes(event.data, ids.data(), ids.size());
            events().push(std::move(event));
        };
        push_ids(CF_EVENT_BATCH_GROUPS_RELEASED, mReleasedBatchGroups);
        mReleasedBatchGroups.clear();
        push_ids(CF_EVENT_BATCH_BUFFERS_RELEASED, mReleasedBatchBuffers);
        mReleasedBatchBuffers.clear();

    }


    LLVector3 unityTurnRate(const LLQuaternion& from, const LLQuaternion& to, F64 dt)
    {
        return turnRate(from, to, dt);
    }
}
