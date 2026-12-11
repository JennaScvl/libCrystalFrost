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

        // Any thread: cf_set_animation_control (0 = off, 1 = the renderer runs the motion controller). The network
        // thread takes it up at its next flush().
        static void requestMode(int32_t mode);

        // The avatar body definitions the visual parameter table comes from (RenderEmitter::init()).
        void setDefinitions(const Appearance* definitions) { mDefinitions = definitions; }

        // The visual parameters Firestorm's procedural motions name (LLEmote, LLHandMotion, LLEyeMotion's blinks,
        // LLPhysicsMotionController): the roots of CF_EVENT_VISUAL_PARAMS.
        static const std::vector<std::string>& motionParamNames();

        // CF_VISUAL_PARAMS_SELFTEST: builds the table from the definitions (no avatar needed) and logs it.
        static bool selfTest(Appearance& appearance);

        // Whether the renderer owns this character's motion-driven visual parameters (it joined, and the table
        // exists). Its avatar physics does not run in the library then.
        bool ownsVisualParams(const LLCharacter* character) const;

        // The parameter table while the mode is on (null otherwise, or if the definitions are missing).
        const Appearance::VisualParamTable* paramTable() const { return mActive ? mTable : nullptr; }

        // Whether flush() has anything to do (the mode is on, or was until now).
        bool busy() const { return mActive || sRequestedMode.load(std::memory_order_relaxed) != 0; }

        // The render bridge's renderer-animation hooks (cf_render_bridge.h).
        void onMotionCommand(LLVOAvatar* avatar, const LLUUID& id, S32 op, F32 start_offset);
        void onMotionsFlush(LLVOAvatar* avatar);
        void onGroundUnderPelvis(LLVOAvatar* avatar, const LLVector3d& ground, const LLVector3& normal);
        // The avatar's joints may have changed (onAvatarSkeleton / onJointOverridesChanged).
        void onSkeletonChanged(LLVOAvatar* avatar);

        // cf_request_animation_asset() (posted to the network thread): send the asset's bytes, fetching it first if
        // the disk cache lacks it; code 1 if that fails.
        void requestAsset(const LLUUID& id);

        // End of RenderEmitter::flush(): the avatars the renderer has (cf_avatar.avatar_id), and the cf_frame clock
        // time of the current LLFrameTimer frame time.
        struct Shown
        {
            LLVOAvatar* avatar = nullptr;
            U64         id = 0;
        };
        void flush(const std::vector<Shown>& shown, F64 clock);

        // Start of RenderEmitter::flush(): undo what the library's own motions wrote to the joined avatars' held
        // parameters since the last frame, before anything reads them.
        void holdVisualParams(const std::vector<Shown>& shown);

        // Logout (RenderEmitter::reset()): forget every avatar and every asset sent.
        void reset();

    private:
        struct Pending
        {
            LLPointer<LLViewerObject> avatar;
            LLUUID                    motion;
            S32                       op = 0;
            F32                       startOffset = 0.f;
            F32                       animTime = 0.f;     // the controller's animation time when it was made
        };
        struct Character
        {
            LLVOAvatar*                     avatar = nullptr;
            U32                             serial = 0;
            cf_character_skeleton           skeleton{};   // last sent (serial aside)
            std::vector<cf_character_joint> joints;       // last sent
            bool                            stateSent = false;
            cf_character_state              state{};      // last sent
            // renderer visual parameters (CF_EVENT_VISUAL_PARAM_WEIGHTS)
            bool                            paramsResolved = false;
            std::vector<LLVisualParam*>     params;       // the table's, on this avatar (null: missing)
            std::vector<LLJoint*>           ownedJoints;  // the table's owned joints (null: missing)
            bool                            restKnown = false;
            std::vector<F32>                rest;         // the weights the library holds (group 1 entries)
            std::vector<U8>                 weightsSent;  // last CF_EVENT_VISUAL_PARAM_WEIGHTS payload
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
        bool   sendAsset(const LLUUID& id);       // false: not in the disk cache
        void   fetchAsset(const LLUUID& id);
        static void onAssetFetched(const LLUUID& id, S32 status);
        bool   buildSkeleton(LLVOAvatar* avatar, U64 id, cf_character_skeleton& header,
                             std::vector<cf_character_joint>& joints) const;
        cf_character_state buildState(LLVOAvatar* avatar, U64 id);
        bool   holdParams(Character& character);
        void   buildWeights(const Character& character, U64 id, std::vector<U8>& payload) const;

        static std::atomic<int32_t>             sRequestedMode;
        static AnimationEmitter*                sInstance;      // for gAssetStorage's callback

        bool                                    mActive = false;    // the mode as of the last flush()
        const Appearance*                       mDefinitions = nullptr;
        const Appearance::VisualParamTable*     mTable = nullptr;   // built on first use (motionParamNames())
        bool                                    mTableSent = false; // CF_EVENT_VISUAL_PARAMS since the mode went on
        std::unordered_set<const LLCharacter*>  mOwned;             // joined avatars, while the table exists
        std::vector<Pending>                    mPending;           // commands since the last flush()
        std::unordered_map<U64, Character>      mCharacters;        // joined avatars, by avatar_id
        std::unordered_set<LLVOAvatar*>         mSkeletonDirty;     // hooks since the last flush()
        std::unordered_map<LLVOAvatar*, Ground> mGround;            // onGroundUnderPelvis(), last value
        F64                                     mLastSkeletonPoll = 0.0;
        std::set<LLUUID>                        mAssetsSent;        // CF_EVENT_ANIMATION_ASSET sent (while on)
        std::set<LLUUID>                        mAssetsFetching;    // gAssetStorage requests outstanding
        std::set<LLUUID>                        mAssetsRequested;   // cf_request_animation_asset() answers owed
    };
}
