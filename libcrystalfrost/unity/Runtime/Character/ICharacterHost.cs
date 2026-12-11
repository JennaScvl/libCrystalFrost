// Part of libcrystalfrost (LGPL 2.1). Everything the character/motion port reads from outside its own classes, and every
// library-side effect it triggers, one member per Firestorm call (named after it). Positions are in the agent frame
// (SL axes, relative to the agent's region) unless "Global", as LLVOAvatar's are.
//
// What stays inside the port (no host member): the skeleton (LLJoint tree, collision volumes, joint aliases: the
// LLAvatarAppearance parts LLCharacter needs), the motion controller, poses, keyframe data, animation data
// ("Hand Pose", "Walk Speed", ...), the skeleton serial number and the pause requests.

namespace CrystalFrost.Runtime.Character
{
    public interface ICharacterHost
    {
        // ---- identity ------------------------------------------------------------------------------------------------

        /// <summary>LLCharacter::getID() (LLVOAvatar::getID(): mID, the avatar's agent / object UUID).</summary>
        LLUUID getID();

        // ---- frame clock (llframetimer, llcriticaldamp) --------------------------------------------------------------

        /// <summary>
        /// LLFrameTimer::getElapsedSeconds() (sFrameTime): the frame clock, in seconds, that LLMotionController::mTimer
        /// (an LLFrameTimer) measures from. Must be the renderer's frame time, constant within one frame.
        /// </summary>
        double getFrameTimeSeconds();

        /// <summary>LLFrameTimer::getFrameCount() (pauseAllMotions' mPausedFrame).</summary>
        int getFrameCount();

        /// <summary>
        /// LLSmoothInterpolation (llcriticaldamp): Firestorm's statics (sTimeDelta = the frame delta), here one
        /// instance stepped once per render frame by the host and shared by all characters. Used by
        /// LLMotion::fadeIn/fadeOut, LLKeyframeMotion::applyConstraint and the procedural motions.
        /// </summary>
        LLSmoothInterpolation getSmoothInterpolation();

        // ---- LLCharacter pure virtuals implemented by LLVOAvatar ---------------------------------------------------

        /// <summary>LLVOAvatar::getCharacterPosition(): mDrawable->getPositionAgent() (else getPositionAgent()).</summary>
        LLVector3 getCharacterPosition();

        /// <summary>LLVOAvatar::getCharacterRotation(): getRotation().</summary>
        LLQuaternion getCharacterRotation();

        /// <summary>LLVOAvatar::getCharacterVelocity(): getVelocity() - mStepObjectVelocity.</summary>
        LLVector3 getCharacterVelocity();

        /// <summary>LLVOAvatar::getCharacterAngularVelocity(): getAngularVelocity().</summary>
        LLVector3 getCharacterAngularVelocity();

        /// <summary>
        /// LLVOAvatar::getGround(in_pos_agent, out_pos_agent, outNorm): LLWorld::resolveStepHeightGlobal between
        /// in_pos +/- 1 m (z), or in_pos and +Z for a UI avatar.
        /// </summary>
        void getGround(LLVector3 inPos, out LLVector3 outPos, out LLVector3 outNorm);

        /// <summary>LLVOAvatar::getTimeDilation(): mRegionp->getTimeDilation(), 1 without a region.</summary>
        float getTimeDilation();

        /// <summary>LLVOAvatar::getPixelArea(): mPixelArea (100000 for a UI avatar). Drives the motion LOD fade.</summary>
        float getPixelArea();

        /// <summary>LLVOAvatar::getPosGlobalFromAgent(position): gAgent.getPosGlobalFromAgent.</summary>
        LLVector3d getPosGlobalFromAgent(LLVector3 position);

        /// <summary>LLVOAvatar::getPosAgentFromGlobal(position): gAgent.getPosAgentFromGlobal.</summary>
        LLVector3 getPosAgentFromGlobal(LLVector3d position);

        /// <summary>LLCharacter::getPreferredPelvisHeight(): mPreferredPelvisHeight (LLVOAvatar sets it from the shape).</summary>
        float getPreferredPelvisHeight();

        // ---- LLVOAvatar overrides of LLCharacter virtuals ----------------------------------------------------------

        /// <summary>
        /// LLVOAvatar::requestStopMotion(motion) (nothing) / LLVOAvatarSelf::requestStopMotion (gAgent.requestStopMotion:
        /// tells the simulator a motion stopped itself). Called when a motion runs out of time or onUpdate returns false.
        /// </summary>
        void requestStopMotion(LLMotion motion);

        /// <summary>
        /// LLVOAvatar::remapMotionID(id), the remap LLVOAvatar::startMotion / stopMotion apply before LLCharacter's
        /// (female walk/run/sit by sex and UseNewWalkRun). CF-CUT(LIBRARY): the Animation Overrider and agent side
        /// effects of those overrides (gAgent.setAFK, onAnimStop, sendAnimationRequest) stay in the library.
        /// </summary>
        LLUUID remapMotionID(LLUUID id);

        // ---- asset fetch (gAssetStorage) ---------------------------------------------------------------------------

        /// <summary>
        /// gAssetStorage->getAssetData(id, AT_ANIMATION, LLKeyframeMotion::onLoadComplete, character id): ask the library
        /// for an animation's raw asset bytes. The answer comes back through LLAnimationAssetStore.supplyAsset /
        /// supplyAssetFailure, which runs onLoadComplete for every character waiting on it. May be answered within
        /// the call.
        /// </summary>
        void requestAnimationAsset(LLUUID asset_id);

        // ---- visual parameters (LLCharacter's visual param map; the morphs live in the library / renderer) ---------

        /// <summary>LLCharacter::setVisualParamWeight(const char* param_name, F32 weight, bool upload_bake).</summary>
        bool setVisualParamWeight(string param_name, float weight, bool upload_bake);

        /// <summary>LLCharacter::setVisualParamWeight(S32 index, F32 weight, bool upload_bake).</summary>
        bool setVisualParamWeight(int index, float weight, bool upload_bake);

        /// <summary>LLCharacter::getVisualParamWeight(const char* param_name).</summary>
        float getVisualParamWeight(string param_name);

        /// <summary>LLCharacter::getVisualParamWeight(S32 index).</summary>
        float getVisualParamWeight(int index);

        /// <summary>LLVOAvatar::updateVisualParams(): apply the changed weights (morphs, skeletal distortions).</summary>
        void updateVisualParams();

        // ---- added for the procedural motions (Character/Motions) --------------------------------------------------

        /// <summary>
        /// LLCharacter::getVisualParam(const char* param_name): the avatar's visual parameter of that name, compared
        /// case-insensitively (Firestorm lower-cases the name before the lookup), or null if there is none. LLEmote
        /// looks up "Express_Closed_Mouth" and its own motion name (e.g. "express_smile"); LLPhysicsMotion looks up
        /// its driver ("Breast_Physics_UpDown_Controller", ...) and controller params ("Breast_Physics_Mass", ...).
        /// The description must stay valid while the character lives (the motions cache it). Weights are read with
        /// getVisualParamWeight(info.getID()) and written with setVisualParamWeight(info.getID(), ...), as
        /// LLCharacter::get/setVisualParamWeight(const LLVisualParam*) do (lookup by id). See
        /// <see cref="ILLVisualParamInfo"/> for how such a write must behave (clamping, driver params).
        /// </summary>
        ILLVisualParamInfo getVisualParam(string param_name);

        /// <summary>
        /// LLCharacter::getUpperBodyMesh() != NULL (LLAvatarAppearance: the system upper-body mesh exists).
        /// LLHandMotion::onActivate only resets the hand morphs when it does.
        /// </summary>
        bool hasUpperBodyMesh();

        /// <summary>
        /// dynamic_cast&lt;LLVOAvatarSelf*&gt;(character) != NULL (LLVOAvatar::isSelf()): this character is the
        /// agent's own avatar. LLPhysicsMotion updates the self avatar's params whatever its pixel area.
        /// </summary>
        bool isSelf();

        /// <summary>
        /// gSavedSettings "AvatarPhysics" (the LLCachedControl&lt;bool&gt; in LLPhysicsMotionController::onUpdate):
        /// avatar physics on/off. Read every update.
        /// </summary>
        bool getAvatarPhysics();

        /// <summary>
        /// LLVOAvatar::sPhysicsLODFactor: clamp(gSavedSettings "RenderAvatarPhysicsLODFactor", 0, MAX_AVATAR_LOD_FACTOR)
        /// (1 by default; 0 freezes avatar physics). Read every update.
        /// </summary>
        float getPhysicsLODFactor();
    }
}
