/*
 * libcrystalfrost - renderer animation (cf_set_animation_control(1); "Renderer animation" in include/libcrystalfrost.h).
 *
 * The renderer runs Firestorm's motion controller itself; the library keeps deciding which motions play. This
 * emitter, owned by cf::RenderEmitter (which forwards the render bridge's motion hooks to it and calls flush() at
 * the end of its own), sends:
 *   - CF_EVENT_MOTION_COMMANDS: every start/stop LLVOAvatar hands its motion controller (cf_render_bridge.h
 *     onMotionCommand / onMotionsFlush), once per library frame; and, when an avatar joins (the mode turned on,
 *     or the avatar became shown while it is on), a START (and STOP) for every motion its controller is playing.
 *   - CF_EVENT_ANIMATION_ASSET: the raw bytes of each keyframe animation a command starts, once per UUID (the disk
 *     cache, else fetched through gAssetStorage); cf_request_animation_asset() sends one again.
 *   - CF_EVENT_CHARACTER_SKELETON / CF_EVENT_CHARACTER_STATE: per shown avatar, when they change.
 *   - CF_EVENT_VISUAL_PARAMS (once, before the first join) and CF_EVENT_VISUAL_PARAM_WEIGHTS (per joined avatar,
 *     when they change): the visual parameters the renderer's motions own ("Renderer visual parameters"). While an
 *     avatar is joined the library holds those parameters at rest (holdVisualParams()) and skips its avatar physics
 *     (ownsVisualParams(), through the render bridge).
 * Nothing is recorded or sent while the mode is off.
 *
 * requestMode() is any thread; everything else is the network thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "libcrystalfrost.h"

#include "cf_appearance.h"

#include "llpointer.h"
#include "lluuid.h"
#include "v3dmath.h"
#include "v3math.h"

class LLCharacter;
class LLJoint;
class LLViewerObject;
class LLVisualParam;
class LLVOAvatar;

namespace cf
{
    class AnimationEmitter
    {
    public:
        AnimationEmitter();
        ~AnimationEmitter();

        static void requestMode(int32_t mode);

        void setDefinitions(const Appearance* definitions) { mDefinitions = definitions; }

        static const std::vector<std::string>& motionParamNames();

        static bool selfTest(Appearance& appearance);

        bool ownsVisualParams(const LLCharacter* character) const;

        const Appearance::VisualParamTable* paramTable() const { return mActive ? mTable : nullptr; }

        bool busy() const { return mActive || sRequestedMode.load(std::memory_order_relaxed) != 0; }

        void onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset);
        void onMotionsFlush(LLVOAvatar* avatar);
        void onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal);
        void onSkeletonChanged(LLVOAvatar* avatar);

        void requestAsset(const LLUUID& id);

        struct Shown
        {
            LLVOAvatar* avatar = nullptr;
            U64         id = 0;
        };
        void flush(const std::vector<Shown>& shown, F64 clock);

        void holdVisualParams(const std::vector<Shown>& shown);

        void reset();

    private:
        struct Pending
        {
            LLPointer<LLViewerObject> avatar;
            LLUUID                    motion;
            S32                       op = 0;
            F32                       startOffset = 0.f;
            F32                       animTime = 0.f;
        };
        struct Character
        {
            LLVOAvatar*                     avatar = nullptr;
            U32                             serial = 0;
            cf_character_skeleton           skeleton{};
            std::vector<cf_character_joint> joints;
            bool                            stateSent = false;
            cf_character_state              state{};
            bool                            paramsResolved = false;
            std::vector<LLVisualParam*>     params;
            std::vector<LLJoint*>           ownedJoints;
            bool                            restKnown = false;
            std::vector<F32>                rest;
            std::vector<U8>                 weightsSent;
        };
        struct Ground
        {
            LLVector3d position;
            LLVector3  normal;
            bool       valid = false;
        };

        void   deactivate();
        void   join(LLVOAvatar* avatar, U64 id, F64 clock, std::vector<cf_motion_command>& commands);
        void   wantAsset(LLVOAvatar* avatar, const LLUUID& id);
        bool   sendAsset(const LLUUID& id);
        void   fetchAsset(const LLUUID& id);
        static void onAssetFetched(const LLUUID& id, S32 status);
        bool   buildSkeleton(LLVOAvatar* avatar, U64 id, cf_character_skeleton& header,
                             std::vector<cf_character_joint>& joints) const;
        cf_character_state buildState(LLVOAvatar* avatar, U64 id);
        bool   holdParams(Character& character);
        void   buildWeights(const Character& character, U64 id, std::vector<U8>& payload) const;

        static std::atomic<int32_t>             sRequestedMode;
        static AnimationEmitter*                sInstance;

        bool                                    mActive = false;
        const Appearance*                       mDefinitions = nullptr;
        const Appearance::VisualParamTable*     mTable = nullptr;
        bool                                    mTableSent = false;
        std::unordered_set<const LLCharacter*>  mOwned;
        std::vector<Pending>                    mPending;
        std::unordered_map<U64, Character>      mCharacters;
        std::unordered_set<LLVOAvatar*>         mSkeletonDirty;
        std::unordered_map<LLVOAvatar*, Ground> mGround;
        F64                                     mLastSkeletonPoll = 0.0;
        std::set<LLUUID>                        mAssetsSent;
        std::set<LLUUID>                        mAssetsFetching;
        std::set<LLUUID>                        mAssetsRequested;
    };
}
