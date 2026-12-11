/*
 * libcrystalfrost - renderer animation (see cf_animation_emit.h and "Renderer animation" in include/libcrystalfrost.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_animation_emit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "cf_event_queue.h"
#include "cf_render_bridge.h"

#include "llagent.h"
#include "llanimationstates.h"
#include "llassetstorage.h"
#include "llavatarappearancedefines.h"
#include "lldriverparam.h"
#include "llfilesystem.h"
#include "llframetimer.h"
#include "llhandmotion.h"
#include "llkeyframemotion.h"
#include "llmotioncontroller.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llvisualparam.h"
#include "llvoavatar.h"

// llhandmotion.cpp: the visual parameter of each LLHandMotion::eHandPose (not declared in its header).
extern const char* gHandPoseNames[LLHandMotion::NUM_HAND_POSES];

namespace cf
{
    static_assert(sizeof(cf_motion_command) == 48, "cf_motion_command is 48 bytes (libcrystalfrost.h)");
    static_assert(sizeof(cf_character_skeleton) == 40, "cf_character_skeleton is 40 bytes (libcrystalfrost.h)");
    static_assert(sizeof(cf_character_joint) == 48, "cf_character_joint is 48 bytes (libcrystalfrost.h)");
    static_assert(sizeof(cf_character_state) == 96, "cf_character_state is 96 bytes (libcrystalfrost.h)");
    static_assert(sizeof(cf_visual_param_weights) == 32, "cf_visual_param_weights is 32 bytes (libcrystalfrost.h)");
    static_assert(render::Bridge::MOTION_START == CF_MOTION_START && render::Bridge::MOTION_STOP == CF_MOTION_STOP
                  && render::Bridge::MOTION_STOP_IMMEDIATE == CF_MOTION_STOP_IMMEDIATE,
                  "cf_render_bridge.h's MotionOp is cf_motion_op");

    namespace
    {
        constexpr F64 SKELETON_POLL_SECONDS = 0.25;    // re-check joined avatars' bones (shape, overrides)
        constexpr F32 PIXEL_AREA_CHANGE = 0.01f;       // relative change of getPixelArea() worth a state record
        constexpr F64 GROUND_HEIGHT_CHANGE = 0.001;    // metres
        constexpr F32 GROUND_NORMAL_CHANGE = 0.001f;

        // protected members, read through pointers to members named via a derived class (as cf_render_emit.cpp's
        // ViewerObjectMotionTimes)
        struct MotionAccess : LLMotion
        {
            static F32 LLMotion::* activation() { return &MotionAccess::mActivationTimestamp; }
        };
        struct ControllerAccess : LLMotionController
        {
            static F32 LLMotionController::* prevTimerElapsed() { return &ControllerAccess::mPrevTimerElapsed; }
            static LLMotionController::motion_set_t LLMotionController::* loading()
            {
                return &ControllerAccess::mLoadingMotions;
            }
        };

        // The cf_frame clock time of the controller's animation time: its last update (updateMotions() /
        // updateMotionsMinimal() read mTimer, an LLFrameTimer, at that frame's time) maps to getAnimTime(), and
        // animation time runs at getTimeFactor() while not paused. `clock` is the current LLFrameTimer frame time's.
        F64 animClock(LLMotionController& controller, F32 anim_time, F64 clock)
        {
            const F32 since_update = controller.getFrameTimer().getElapsedTimeF32()
                                   - controller.*ControllerAccess::prevTimerElapsed();
            const F64 updated = clock - (F64)llmax(0.f, since_update);
            const F32 factor = controller.getTimeFactor();
            const F32 behind = controller.getAnimTime() - anim_time;
            if (controller.isPaused() || !(factor > 0.f) || !(behind > 0.f))
            {
                return updated;
            }
            return updated - (F64)(behind / factor);
        }

        cf_motion_command command(U64 avatar_id, const LLUUID& motion, S32 op, F64 time, F32 start_offset)
        {
            cf_motion_command out{};
            out.avatar_id = avatar_id;
            std::memcpy(out.motion, motion.mData, sizeof(out.motion));
            out.time = time;
            out.op = op;
            out.start_offset = start_offset;
            return out;
        }

        void put(float (&out)[3], const LLVector3& v)
        {
            out[0] = v.mV[VX];
            out[1] = v.mV[VY];
            out[2] = v.mV[VZ];
        }

        void put(double (&out)[3], const LLVector3d& v)
        {
            out[0] = v.mdV[VX];
            out[1] = v.mdV[VY];
            out[2] = v.mdV[VZ];
        }

        void pushAssetFailure(const LLUUID& id)
        {
            Event event;
            event.type = CF_EVENT_ANIMATION_ASSET;
            event.code = 1;
            event.text = id.asString();
            events().push(std::move(event));
        }

        // Whether `next` differs from what the renderer has (`last`) enough to send.
        bool stateChanged(const cf_character_state& last, const cf_character_state& next)
        {
            if (last.flags != next.flags || last.update_period != next.update_period
                || last.time_factor != next.time_factor || last.physics_lod_factor != next.physics_lod_factor
                || std::memcmp(last.look_at_global, next.look_at_global, sizeof(next.look_at_global)) != 0
                || std::memcmp(last.point_at_global, next.point_at_global, sizeof(next.point_at_global)) != 0)
            {
                return true;
            }
            const F32 area_change = std::fabs(next.pixel_area - last.pixel_area);
            if (area_change > PIXEL_AREA_CHANGE * llmax(last.pixel_area, 1.f))
            {
                return true;
            }
            if (std::fabs((F64)next.ground_height - (F64)last.ground_height) > GROUND_HEIGHT_CHANGE)
            {
                return true;
            }
            for (S32 k = 0; k < 3; ++k)
            {
                if (std::fabs(next.ground_normal[k] - last.ground_normal[k]) > GROUND_NORMAL_CHANGE)
                {
                    return true;
                }
            }
            return false;
        }
    }

    namespace
    {
        // One joint of CF_EVENT_CHARACTER_SKELETON / CF_EVENT_VISUAL_PARAM_WEIGHTS.
        cf_character_joint characterJoint(LLJoint* joint)
        {
            cf_character_joint out{};
            out.joint_num = joint->getJointNum();
            LLVector3 override_value;
            LLUUID mesh_id;
            if (joint->hasAttachmentPosOverride(override_value, mesh_id))
            {
                out.flags |= CF_CHARACTER_JOINT_POSITION_OVERRIDE;
            }
            if (joint->hasAttachmentScaleOverride(override_value, mesh_id))
            {
                out.flags |= CF_CHARACTER_JOINT_SCALE_OVERRIDE;
            }
            put(out.position, joint->getPosition());
            put(out.scale, joint->getScale());
            put(out.default_position, joint->getDefaultPosition());
            return out;
        }
    }

    std::atomic<int32_t> AnimationEmitter::sRequestedMode{ 0 };
    AnimationEmitter*    AnimationEmitter::sInstance = nullptr;

    AnimationEmitter::AnimationEmitter()
    {
        sInstance = this;
    }

    AnimationEmitter::~AnimationEmitter()
    {
        if (sInstance == this)
        {
            sInstance = nullptr;
        }
    }

    void AnimationEmitter::requestMode(int32_t mode)
    {
        sRequestedMode.store(mode != 0 ? 1 : 0, std::memory_order_release);
    }

    // ---- hooks -----------------------------------------------------------------------------------------------------

    void AnimationEmitter::onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset)
    {
        // Off, or the motion controller's own (render::MotionScope): the renderer's controller does those itself.
        if (!mActive || !avatar || render::inMotionScope())
        {
            return;
        }
        Pending pending;
        pending.avatar = avatar;
        pending.motion = id;
        pending.op = op;
        pending.startOffset = start_offset;
        pending.animTime = avatar->getMotionController().getAnimTime();
        mPending.push_back(std::move(pending));
    }

    // LLMotionController::flushAllMotions(): every active motion is deactivated, then restarted (in the active list's
    // order) at its own elapsed time, as startMotion(id, mAnimTime - activation).
    void AnimationEmitter::onMotionsFlush(LLVOAvatar* avatar)
    {
        if (!mActive || !avatar || render::inMotionScope())
        {
            return;
        }
        LLMotionController& controller = avatar->getMotionController();
        const F32 now = controller.getAnimTime();
        std::vector<Pending> restarts;
        for (LLMotion* motion : controller.getActiveMotions())
        {
            if (!motion)
            {
                continue;
            }
            Pending stop;
            stop.avatar = avatar;
            stop.motion = motion->getID();
            stop.op = CF_MOTION_STOP_IMMEDIATE;
            stop.animTime = now;
            mPending.push_back(stop);

            Pending start = stop;
            start.op = CF_MOTION_START;
            start.startOffset = now - motion->*MotionAccess::activation();
            restarts.push_back(std::move(start));
        }
        mPending.insert(mPending.end(), restarts.begin(), restarts.end());
    }

    void AnimationEmitter::onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal)
    {
        if (!mActive || !avatar)
        {
            return;
        }
        Ground& entry = mGround[avatar];
        entry.position = ground;
        entry.normal = normal;
        entry.valid = true;
    }

    void AnimationEmitter::onSkeletonChanged(LLVOAvatar* avatar)
    {
        if (mActive && avatar)
        {
            mSkeletonDirty.insert(avatar);
        }
    }

    // ---- animation assets ------------------------------------------------------------------------------------------

    void AnimationEmitter::requestAsset(const LLUUID& id)
    {
        if (id.isNull())
        {
            pushAssetFailure(id);
            return;
        }
        if (sendAsset(id))
        {
            return;
        }
        mAssetsRequested.insert(id);
        fetchAsset(id);
    }

    // A keyframe motion's asset (built-in procedural motions have none), once per UUID while the mode is on. A motion
    // the controller could not create (its asset failed before) is asked for too: the answer is code 1 then.
    void AnimationEmitter::wantAsset(LLVOAvatar* avatar, const LLUUID& id)
    {
        if (id.isNull() || mAssetsSent.count(id) || mAssetsFetching.count(id))
        {
            return;
        }
        LLMotion* motion = avatar ? avatar->findMotion(id) : nullptr;
        if (motion && !dynamic_cast<LLKeyframeMotion*>(motion))
        {
            return;
        }
        if (!sendAsset(id))
        {
            fetchAsset(id);
        }
    }

    // LLKeyframeMotion::onLoadComplete() reads the asset from the disk cache (LLFileSystem); so does this.
    bool AnimationEmitter::sendAsset(const LLUUID& id)
    {
        if (!LLFileSystem::getExists(id, LLAssetType::AT_ANIMATION))
        {
            return false;
        }
        LLFileSystem file(id, LLAssetType::AT_ANIMATION, LLFileSystem::READ);
        const S32 size = file.getSize();
        if (size <= 0)
        {
            return false;
        }
        Event event;
        event.type = CF_EVENT_ANIMATION_ASSET;
        event.text = id.asString();
        event.data.resize(size);
        if (!file.read(event.data.data(), size))
        {
            return false;
        }
        events().push(std::move(event));
        if (mActive)
        {
            mAssetsSent.insert(id);
        }
        mAssetsRequested.erase(id);
        return true;
    }

    // As LLKeyframeMotion::onInitialize() fetches it (gAssetStorage merges this with its own request in flight). The
    // callback may run before getAssetData() returns (a cached asset, a null UUID, shutdown).
    void AnimationEmitter::fetchAsset(const LLUUID& id)
    {
        if (mAssetsFetching.count(id))
        {
            return;
        }
        if (!gAssetStorage)
        {
            mAssetsRequested.erase(id);
            if (mActive)
            {
                mAssetsSent.insert(id);     // answered (code 1); cf_request_animation_asset() asks again
            }
            pushAssetFailure(id);
            return;
        }
        mAssetsFetching.insert(id);
        const LLGetAssetCallback callback = [](const LLUUID& asset_id, LLAssetType::EType, void*, S32 status, LLExtStat)
        {
            onAssetFetched(asset_id, status);
        };
        gAssetStorage->getAssetData(id, LLAssetType::AT_ANIMATION, callback, nullptr, false);
    }

    void AnimationEmitter::onAssetFetched(const LLUUID& id, S32 status)
    {
        AnimationEmitter* self = sInstance;
        if (!self)
        {
            return;
        }
        const bool fetching = self->mAssetsFetching.erase(id) > 0;
        const bool requested = self->mAssetsRequested.count(id) > 0;
        if (!fetching && !requested)
        {
            return;     // forgotten meanwhile (the mode went off, logout)
        }
        if (status == LL_ERR_NOERR && self->sendAsset(id))
        {
            return;
        }
        LL_WARNS("libcrystalfrost") << "Animation asset " << id << " not available for the renderer (status " << status
                                 << ")" << LL_ENDL;
        self->mAssetsRequested.erase(id);
        if (self->mActive)
        {
            self->mAssetsSent.insert(id);   // answered (code 1); cf_request_animation_asset() asks again
        }
        pushAssetFailure(id);
    }

    // ---- skeleton and state ----------------------------------------------------------------------------------------

    // Every joint by joint number: the bones (LLAvatarAppearance::mSkeleton, joint numbers 0..mNumBones-1), then the
    // collision volumes (mNumBones + i).
    bool AnimationEmitter::buildSkeleton(LLVOAvatar* avatar, U64 id, cf_character_skeleton& header,
                                         std::vector<cf_character_joint>& joints) const
    {
        header = cf_character_skeleton{};
        header.avatar_id = id;
        put(header.body_size, avatar->mBodySize);
        header.pelvis_to_foot = avatar->getPelvisToFoot();
        header.hover = avatar->getVisualParamWeight(LLAvatarAppearanceDefines::AVATAR_HOVER);

        joints.clear();
        auto add = [&joints](LLJoint* joint)
        {
            joints.push_back(characterJoint(joint));
        };
        const S32 bones = static_cast<S32>(avatar->getSkeletonJointCount());
        for (S32 i = 0; i < bones; ++i)
        {
            if (LLJoint* joint = avatar->getSkeletonJoint(i))
            {
                add(joint);
            }
        }
        if (avatar->mCollisionVolumes)
        {
            for (S32 i = 0; i < avatar->mNumCollisionVolumes; ++i)
            {
                add(&avatar->mCollisionVolumes[i]);
            }
        }
        header.joint_count = static_cast<S32>(joints.size());
        return !joints.empty();
    }

    cf_character_state AnimationEmitter::buildState(LLVOAvatar* avatar, U64 id)
    {
        cf_character_state state{};
        state.avatar_id = id;
        U32 flags = 0;
        if (avatar->isVisible())
        {
            flags |= CF_CHARACTER_VISIBLE;
        }
        if (avatar->areAnimationsPaused())
        {
            flags |= CF_CHARACTER_PAUSED;
        }
        if (avatar->isSelf())
        {
            flags |= CF_CHARACTER_SELF;
        }
        if (avatar->mInAir)
        {
            flags |= CF_CHARACTER_IN_AIR;
        }
        if (avatar->isSitting())
        {
            flags |= CF_CHARACTER_SITTING;
        }
        // LLPhysicsMotionController::onUpdate() / LLPhysicsMotion::onUpdate() read these.
        static LLCachedControl<bool> av_physics(gSavedSettings, "AvatarPhysics");
        if (av_physics)
        {
            flags |= CF_CHARACTER_AVATAR_PHYSICS;
        }
        state.physics_lod_factor = LLVOAvatar::sPhysicsLODFactor;
        // LLHUDEffectLookAt::calcTargetPosition(): "LookAtPoint" is the target relative to mHeadp's world position;
        // LLHUDEffectPointAt::calcTargetPosition(): "PointAtPoint" relative to the avatar's getRenderPosition(). Both
        // agent frame.
        if (const LLVector3* look_at = static_cast<const LLVector3*>(avatar->getAnimationData("LookAtPoint")))
        {
            if (avatar->mHeadp)
            {
                flags |= CF_CHARACTER_LOOK_AT;
                put(state.look_at_global, gAgent.getPosGlobalFromAgent(avatar->mHeadp->getWorldPosition() + *look_at));
            }
        }
        if (const LLVector3* point_at = static_cast<const LLVector3*>(avatar->getAnimationData("PointAtPoint")))
        {
            flags |= CF_CHARACTER_POINT_AT;
            put(state.point_at_global, gAgent.getPosGlobalFromAgent(avatar->getRenderPosition() + *point_at));
        }
        state.flags = flags;
        state.update_period = avatar->getUpdatePeriod();
        state.pixel_area = avatar->getPixelArea();
        state.time_factor = avatar->getMotionController().getTimeFactor();

        // The server's foot plane (LLVOAvatar::mFootPlane, from the avatar's ObjectUpdate collision plane), which
        // LLWorld::resolveStepHeightGlobal() tests in getGround(): normal in ground_normal, plane constant (region frame)
        // in ground_height. Unset (isExactlyClear) = no CF_CHARACTER_FOOT_PLANE; getGround() then uses the land only.
        if (!avatar->mFootPlane.isExactlyClear())
        {
            flags |= CF_CHARACTER_FOOT_PLANE;
            state.flags = flags;
        }
        put(state.ground_normal, LLVector3(avatar->mFootPlane.mV));
        state.ground_height = avatar->mFootPlane.mV[VW];
        return state;
    }

    // ---- renderer visual parameters --------------------------------------------------------------------------------

    const std::vector<std::string>& AnimationEmitter::motionParamNames()
    {
        static const std::vector<std::string> names = []()
        {
            std::vector<std::string> out;
            // LLEmote: LLVOAvatar registers it for these motions; LLMotionController::createMotion() names a motion
            // gAnimLibrary.animStateToString(id), and LLEmote::onActivate() looks its parameter up by that name. It
            // also cross-fades against Express_Closed_Mouth.
            const LLUUID* emotes[] = {
                &ANIM_AGENT_EXPRESS_AFRAID, &ANIM_AGENT_EXPRESS_ANGER, &ANIM_AGENT_EXPRESS_BORED,
                &ANIM_AGENT_EXPRESS_CRY, &ANIM_AGENT_EXPRESS_DISDAIN, &ANIM_AGENT_EXPRESS_EMBARRASSED,
                &ANIM_AGENT_EXPRESS_FROWN, &ANIM_AGENT_EXPRESS_KISS, &ANIM_AGENT_EXPRESS_LAUGH,
                &ANIM_AGENT_EXPRESS_OPEN_MOUTH, &ANIM_AGENT_EXPRESS_REPULSED, &ANIM_AGENT_EXPRESS_SAD,
                &ANIM_AGENT_EXPRESS_SHRUG, &ANIM_AGENT_EXPRESS_SMILE, &ANIM_AGENT_EXPRESS_SURPRISE,
                &ANIM_AGENT_EXPRESS_TONGUE_OUT, &ANIM_AGENT_EXPRESS_TOOTHSMILE, &ANIM_AGENT_EXPRESS_WINK,
                &ANIM_AGENT_EXPRESS_WORRY };
            for (const LLUUID* id : emotes)
            {
                if (const char* name = gAnimLibrary.animStateToString(*id))
                {
                    out.push_back(name);
                }
            }
            out.push_back("Express_Closed_Mouth");
            // LLHandMotion: one parameter per pose (HAND_POSE_SPREAD's is empty).
            for (S32 pose = 0; pose < LLHandMotion::NUM_HAND_POSES; ++pose)
            {
                if (gHandPoseNames[pose] && *gHandPoseNames[pose])
                {
                    out.push_back(gHandPoseNames[pose]);
                }
            }
            // LLEyeMotion (llheadrotmotion.cpp): blinks.
            out.push_back("Blink_Left");
            out.push_back("Blink_Right");
            // LLPhysicsMotionController::onInitialize(): each LLPhysicsMotion's driver and its controller parameters.
            struct Physics { const char* part; const char* direction; };
            const Physics motions[] = { { "Breast", "InOut" }, { "Breast", "UpDown" }, { "Breast", "LeftRight" },
                                        { "Butt", "UpDown" }, { "Butt", "LeftRight" }, { "Belly", "UpDown" } };
            for (const Physics& motion : motions)
            {
                const std::string part = motion.part;
                const std::string prefix = part + "_Physics_" + motion.direction + "_";
                for (const char* controller : { "Mass", "Gravity", "Drag" })
                {
                    const std::string name = part + "_Physics_" + controller;
                    if (std::find(out.begin(), out.end(), name) == out.end())
                    {
                        out.push_back(name);
                    }
                }
                for (const char* controller : { "Controller", "Damping", "Max_Effect", "Spring", "Gain" })
                {
                    out.push_back(prefix + controller);
                }
            }
            return out;
        }();
        return names;
    }

    bool AnimationEmitter::selfTest(Appearance& appearance)
    {
        const Appearance::VisualParamTable* table = appearance.load()
            ? appearance.visualParamTable(motionParamNames()) : nullptr;
        if (!table)
        {
            LL_WARNS("libcrystalfrost") << "Renderer visual parameters self-test: no avatar definitions" << LL_ENDL;
            return false;
        }
        // Walk the payload as the renderer would.
        const std::vector<U8>& data = table->payload;
        bool ok = data.size() >= sizeof(cf_visual_params);
        size_t pos = sizeof(cf_visual_params);
        S32 driven = 0, morphs = 0, volumes = 0, joints = 0;
        if (ok)
        {
            cf_visual_params header;
            std::memcpy(&header, data.data(), sizeof(header));
            ok = header.param_count == static_cast<S32>(table->ids.size());
            for (S32 i = 0; ok && i < header.param_count; ++i)
            {
                cf_visual_param param;
                if (pos + sizeof(param) > data.size())
                {
                    ok = false;
                    break;
                }
                std::memcpy(&param, data.data() + pos, sizeof(param));
                pos += sizeof(param) + param.driven_count * sizeof(cf_visual_param_driven)
                     + param.morph_count * sizeof(cf_visual_param_morph)
                     + (param.volume_count + param.joint_count) * sizeof(cf_visual_param_joint);
                ok = param.id == table->ids[i] && pos <= data.size();
                driven += param.driven_count;
                morphs += param.morph_count;
                volumes += param.volume_count;
                joints += param.joint_count;
            }
            ok = ok && pos == data.size();
        }
        std::string owned;
        for (const std::string& name : table->ownedJointNames)
        {
            owned += (owned.empty() ? "" : " ") + name;
        }
        LL_INFOS("libcrystalfrost") << "Renderer visual parameters self-test: " << (ok ? "ok" : "FAILED") << ", "
                                 << data.size() << " bytes, " << table->ids.size() << " params from "
                                 << table->roots << " of " << motionParamNames().size() << " names ("
                                 << table->missing.size() << " missing): "
                                 << table->typeCounts[CF_VISUAL_PARAM_DRIVER] << " drivers, "
                                 << table->typeCounts[CF_VISUAL_PARAM_MORPH] << " morphs, "
                                 << table->typeCounts[CF_VISUAL_PARAM_SKELETAL] << " skeletal distortions, "
                                 << table->typeCounts[CF_VISUAL_PARAM_OTHER] << " other; " << driven
                                 << " driven entries, " << morphs << " blend shapes, " << volumes << " volume morphs, "
                                 << joints << " joint deltas; owned joints: " << owned << " (bone count "
                                 << table->boneCount << ")" << LL_ENDL;
        return ok && table->missing.empty();
    }

    bool AnimationEmitter::ownsVisualParams(const LLCharacter* character) const
    {
        return character && !mOwned.empty() && mOwned.count(character) != 0;
    }

    // Holding: the library's own motions write the table's group 1 parameters (VISUAL_PARAM_GROUP_ANIMATABLE; nothing
    // else does) on its avatar; while the renderer owns them they go back to rest: the default weight, a driven one as
    // its table drivers drive it at theirs (LLDriverParam::setWeight()), applied by updateVisualParams(). Other groups
    // are the appearance's. True when it changed anything.
    bool AnimationEmitter::holdParams(Character& character)
    {
        LLVOAvatar* avatar = character.avatar;
        const Appearance::VisualParamTable& table = *mTable;
        const size_t count = table.ids.size();
        if (!character.paramsResolved)
        {
            character.paramsResolved = true;
            character.params.assign(count, nullptr);
            for (size_t i = 0; i < count; ++i)
            {
                character.params[i] = avatar->getVisualParam(table.ids[i]);
            }
            character.ownedJoints.clear();
            const S32 bones = static_cast<S32>(avatar->getSkeletonJointCount());
            for (size_t j = 0; j < table.ownedJoints.size(); ++j)
            {
                const S32 number = table.ownedJoints[j];
                LLJoint* joint = nullptr;
                if (number < bones)
                {
                    joint = avatar->getSkeletonJoint(number);
                }
                else if (avatar->mCollisionVolumes && number - bones < avatar->mNumCollisionVolumes)
                {
                    joint = &avatar->mCollisionVolumes[number - bones];
                }
                if (joint && joint->getName() != table.ownedJointNames[j])
                {
                    LL_WARNS_ONCE("libcrystalfrost") << "Renderer visual parameters: joint " << number << " is "
                                                  << joint->getName() << ", not " << table.ownedJointNames[j] << LL_ENDL;
                    joint = nullptr;
                }
                character.ownedJoints.push_back(joint);
            }
            character.rest.assign(count, 0.f);
            character.restKnown = false;
        }

        bool moved = !character.restKnown;
        for (size_t i = 0; i < count && !moved; ++i)
        {
            const LLVisualParam* param = character.params[i];
            moved = param && table.groups[i] == VISUAL_PARAM_GROUP_ANIMATABLE && !param->isAnimating()
                 && param->getWeight() != character.rest[i];
        }
        if (!moved)
        {
            return false;
        }
        // Drivers first (they set their driven parameters), then the rest of group 1.
        for (size_t i = 0; i < count; ++i)
        {
            LLVisualParam* param = character.params[i];
            if (param && table.types[i] == CF_VISUAL_PARAM_DRIVER && !param->isAnimating())
            {
                const bool held = table.groups[i] == VISUAL_PARAM_GROUP_ANIMATABLE;
                const LLDriverParam* driver = dynamic_cast<const LLDriverParam*>(param);
                if (held || (driver && driver->getDrivenParamsCount() > 0))
                {
                    param->setWeight(held ? param->getDefaultWeight() : param->getWeight(), false);
                }
            }
        }
        for (size_t i = 0; i < count; ++i)
        {
            LLVisualParam* param = character.params[i];
            if (param && table.groups[i] == VISUAL_PARAM_GROUP_ANIMATABLE && table.types[i] != CF_VISUAL_PARAM_DRIVER
                && !table.drivenByTable[i] && !param->isAnimating())
            {
                param->setWeight(param->getDefaultWeight(), false);
            }
        }
        avatar->updateVisualParams();
        for (size_t i = 0; i < count; ++i)
        {
            character.rest[i] = character.params[i] ? character.params[i]->getWeight() : 0.f;
        }
        character.restKnown = true;
        return true;
    }

    // CF_EVENT_VISUAL_PARAM_WEIGHTS: every table parameter's weight (held ones at rest), then the owned joints.
    void AnimationEmitter::buildWeights(const Character& character, U64 id, std::vector<U8>& payload) const
    {
        LLVOAvatar* avatar = character.avatar;
        cf_visual_params table_header;
        std::memcpy(&table_header, mTable->payload.data(), sizeof(table_header));

        std::vector<cf_character_joint> joints;
        for (LLJoint* joint : character.ownedJoints)
        {
            if (joint)
            {
                joints.push_back(characterJoint(joint));
            }
        }
        cf_visual_param_weights header{};
        header.avatar_id = id;
        header.table_serial = table_header.serial;
        header.sex = avatar->getSex();
        header.param_count = static_cast<S32>(character.params.size());
        header.joint_count = static_cast<S32>(joints.size());
        payload.resize(sizeof(header) + sizeof(F32) * character.params.size() + sizeof(cf_character_joint) * joints.size());
        U8* out = payload.data();
        std::memcpy(out, &header, sizeof(header));
        out += sizeof(header);
        for (const LLVisualParam* param : character.params)
        {
            const F32 weight = param ? param->getWeight() : 0.f;
            std::memcpy(out, &weight, sizeof(weight));
            out += sizeof(weight);
        }
        if (!joints.empty())
        {
            std::memcpy(out, joints.data(), sizeof(cf_character_joint) * joints.size());
        }
    }

    void AnimationEmitter::holdVisualParams(const std::vector<Shown>& shown)
    {
        if (!mActive || !mTable || mOwned.empty())
        {
            return;
        }
        for (const Shown& entry : shown)
        {
            auto found = mCharacters.find(entry.id);
            if (found != mCharacters.end() && entry.avatar && found->second.avatar == entry.avatar
                && !entry.avatar->isDead())
            {
                holdParams(found->second);
            }
        }
    }

    // ---- per frame -------------------------------------------------------------------------------------------------

    // An avatar joins mid-play: a START for every motion its controller plays, oldest first (the active list is
    // newest first), each at the controller's last update (time = animClock(now)) with start_offset = its elapsed
    // animation time (now - activation), so the renderer's controller (activation = its animation time at `time` -
    // start_offset) has the same motion time. A motion easing out gets a STOP at its stop time; a motion still
    // loading (started, not yet activated) gets start_offset 0, as Firestorm activates it when it loads.
    void AnimationEmitter::join(LLVOAvatar* avatar, U64 id, F64 clock, std::vector<cf_motion_command>& commands)
    {
        LLMotionController& controller = avatar->getMotionController();
        const F32 now = controller.getAnimTime();
        const F64 updated = animClock(controller, now, clock);
        const LLMotionController::motion_list_t& active = controller.getActiveMotions();
        for (auto it = active.rbegin(); it != active.rend(); ++it)
        {
            LLMotion* motion = *it;
            if (!motion)
            {
                continue;
            }
            commands.push_back(command(id, motion->getID(), CF_MOTION_START, updated,
                                       now - motion->*MotionAccess::activation()));
            if (motion->isStopped())
            {
                commands.push_back(command(id, motion->getID(), CF_MOTION_STOP,
                                           animClock(controller, motion->getStopTime(), clock), 0.f));
            }
            wantAsset(avatar, motion->getID());
        }
        for (LLMotion* motion : controller.*ControllerAccess::loading())
        {
            if (motion && !motion->isStopped())
            {
                commands.push_back(command(id, motion->getID(), CF_MOTION_START, updated, 0.f));
                wantAsset(avatar, motion->getID());
            }
        }
    }

    void AnimationEmitter::deactivate()
    {
        mActive = false;
        mTableSent = false;
        mOwned.clear();
        mPending.clear();
        mCharacters.clear();
        mSkeletonDirty.clear();
        mGround.clear();
        mAssetsSent.clear();
        mAssetsFetching.clear();    // their answers are dropped (cf_request_animation_asset()'s are still sent)
    }

    void AnimationEmitter::reset()
    {
        const bool active = mActive;
        deactivate();
        mAssetsRequested.clear();
        mActive = active;
    }

    void AnimationEmitter::flush(const std::vector<Shown>& shown, F64 clock)
    {
        if (sRequestedMode.load(std::memory_order_acquire) == 0)
        {
            if (mActive)
            {
                deactivate();
            }
            return;
        }
        if (!mActive)
        {
            // Turned on: every shown avatar joins below; nothing was recorded while off.
            mActive = true;
            mPending.clear();
            mCharacters.clear();
        }

        // The avatars the renderer has now (built: their joints exist).
        std::unordered_map<LLVOAvatar*, U64> shown_ids;
        for (const Shown& entry : shown)
        {
            if (entry.avatar && entry.id != 0 && !entry.avatar->isDead() && entry.avatar->isBuilt())
            {
                shown_ids[entry.avatar] = entry.id;
            }
        }
        for (auto it = mCharacters.begin(); it != mCharacters.end(); )
        {
            auto found = shown_ids.find(it->second.avatar);
            if (found == shown_ids.end() || found->second != it->first)
            {
                it = mCharacters.erase(it);
            }
            else
            {
                ++it;
            }
        }
        for (auto it = mGround.begin(); it != mGround.end(); )
        {
            it = shown_ids.count(it->first) ? std::next(it) : mGround.erase(it);
        }

        // This frame's commands, in order, for avatars that had joined before it.
        std::vector<cf_motion_command> commands;
        for (Pending& pending : mPending)
        {
            LLViewerObject* object = pending.avatar.get();
            LLVOAvatar* avatar = (object && !object->isDead()) ? object->asAvatar() : nullptr;
            auto found = avatar ? shown_ids.find(avatar) : shown_ids.end();
            if (found == shown_ids.end() || !mCharacters.count(found->second))
            {
                continue;   // not shown, or joining now: its join below has the result
            }
            commands.push_back(command(found->second, pending.motion, pending.op,
                                       animClock(avatar->getMotionController(), pending.animTime, clock),
                                       pending.startOffset));
            if (pending.op == CF_MOTION_START)
            {
                wantAsset(avatar, pending.motion);
            }
        }
        mPending.clear();

        // Avatars joining: the mode turned on, or they became shown.
        for (const auto& entry : shown_ids)
        {
            if (!mCharacters.count(entry.second))
            {
                Character& character = mCharacters[entry.second];
                character.avatar = entry.first;
                join(entry.first, entry.second, clock, commands);
            }
        }

        // Renderer visual parameters: the table before the first join, then every joined avatar's held parameters
        // back at rest before its joints are read.
        if (!mTable && mDefinitions)
        {
            mTable = mDefinitions->visualParamTable(motionParamNames());
        }
        if (mTable && !mTableSent && !mCharacters.empty())
        {
            Event event;
            event.type = CF_EVENT_VISUAL_PARAMS;
            event.data = mTable->payload;
            events().push(std::move(event));
            mTableSent = true;
        }
        mOwned.clear();
        if (mTable)
        {
            for (auto& entry : mCharacters)
            {
                holdParams(entry.second);
                mOwned.insert(static_cast<const LLCharacter*>(entry.second.avatar));
            }
        }

        // CF_EVENT_CHARACTER_SKELETON: on joining, after a hook said the joints changed, and polled (the bones and the
        // header; collision volumes ride along, their later changes come with CF_EVENT_AVATAR_MOTIONS, or for the joints
        // the renderer owns, with CF_EVENT_VISUAL_PARAM_WEIGHTS).
        const F64 now = LLTimer::getTotalSeconds();
        const bool poll = now - mLastSkeletonPoll >= SKELETON_POLL_SECONDS;
        if (poll)
        {
            mLastSkeletonPoll = now;
        }
        for (auto& entry : mCharacters)
        {
            Character& character = entry.second;
            LLVOAvatar* avatar = character.avatar;
            const bool fresh = character.joints.empty();
            const bool hooked = mSkeletonDirty.count(avatar) != 0;
            const bool header_moved = !fresh
                && (character.skeleton.pelvis_to_foot != avatar->getPelvisToFoot()
                    || character.skeleton.hover != avatar->getVisualParamWeight(LLAvatarAppearanceDefines::AVATAR_HOVER)
                    || character.skeleton.body_size[0] != avatar->mBodySize.mV[VX]
                    || character.skeleton.body_size[1] != avatar->mBodySize.mV[VY]
                    || character.skeleton.body_size[2] != avatar->mBodySize.mV[VZ]);
            if (!fresh && !hooked && !poll && !header_moved)
            {
                continue;
            }
            cf_character_skeleton header;
            std::vector<cf_character_joint> joints;
            if (!buildSkeleton(avatar, entry.first, header, joints))
            {
                continue;
            }
            if (!fresh)
            {
                const S32 bones = llmin(static_cast<S32>(avatar->getSkeletonJointCount()), header.joint_count);
                header.serial = character.skeleton.serial;
                const bool same = std::memcmp(&header, &character.skeleton, sizeof(header)) == 0
                    && character.joints.size() == joints.size()
                    && std::memcmp(joints.data(), character.joints.data(), sizeof(cf_character_joint) * bones) == 0;
                if (same)
                {
                    continue;
                }
            }
            header.serial = ++character.serial;
            Event event;
            event.type = CF_EVENT_CHARACTER_SKELETON;
            event.data.resize(sizeof(header) + sizeof(cf_character_joint) * joints.size());
            std::memcpy(event.data.data(), &header, sizeof(header));
            std::memcpy(event.data.data() + sizeof(header), joints.data(), sizeof(cf_character_joint) * joints.size());
            events().push(std::move(event));
            character.skeleton = header;
            character.joints.swap(joints);
        }
        mSkeletonDirty.clear();

        // CF_EVENT_CHARACTER_STATE: the records that changed, one event.
        std::vector<cf_character_state> states;
        for (auto& entry : mCharacters)
        {
            Character& character = entry.second;
            const cf_character_state state = buildState(character.avatar, entry.first);
            if (!character.stateSent || stateChanged(character.state, state))
            {
                states.push_back(state);
                character.state = state;
                character.stateSent = true;
            }
        }
        if (!states.empty())
        {
            Event event;
            event.type = CF_EVENT_CHARACTER_STATE;
            const S32 count = static_cast<S32>(states.size());
            event.data.resize(sizeof(count) + sizeof(cf_character_state) * states.size());
            std::memcpy(event.data.data(), &count, sizeof(count));
            std::memcpy(event.data.data() + sizeof(count), states.data(), sizeof(cf_character_state) * states.size());
            events().push(std::move(event));
        }

        // CF_EVENT_VISUAL_PARAM_WEIGHTS: per avatar, when they changed (after its skeleton and state).
        if (mTable)
        {
            for (auto& entry : mCharacters)
            {
                Character& character = entry.second;
                std::vector<U8> weights;
                buildWeights(character, entry.first, weights);
                if (weights != character.weightsSent)
                {
                    Event event;
                    event.type = CF_EVENT_VISUAL_PARAM_WEIGHTS;
                    event.data = weights;
                    events().push(std::move(event));
                    character.weightsSent.swap(weights);
                }
            }
        }

        // CF_EVENT_MOTION_COMMANDS: one per library frame, after the skeletons and states its avatars need.
        if (!commands.empty())
        {
            Event event;
            event.type = CF_EVENT_MOTION_COMMANDS;
            const S32 count = static_cast<S32>(commands.size());
            event.data.resize(sizeof(count) + sizeof(cf_motion_command) * commands.size());
            std::memcpy(event.data.data(), &count, sizeof(count));
            std::memcpy(event.data.data() + sizeof(count), commands.data(), sizeof(cf_motion_command) * commands.size());
            events().push(std::move(event));
        }
    }
}
