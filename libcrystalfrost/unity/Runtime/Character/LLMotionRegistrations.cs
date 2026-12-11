// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llvoavatar.cpp LLVOAvatar::initInstance:
// the registerMotion list (the libcrystalfrost port: port/llvoavatar.cpp, same list).

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// LLVOAvatar::initInstance's motion registrations. Firestorm runs them when the first avatar is created
    /// (LLCharacter::sInstances.size() == 1); the registry is static, so calling this again re-registers the same
    /// constructors and changes nothing. Ids not listed are plain LLKeyframeMotions (LLMotionRegistry::createMotion).
    /// </summary>
    public static class LLMotionRegistrations
    {
        public static void registerAvatarMotions(LLCharacter character)
        {
            character.registerMotion(LLAnimationStates.ANIM_AGENT_DO_NOT_DISTURB, LLNullMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_CROUCH, LLKeyframeStandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_CROUCHWALK, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_AFRAID, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_ANGER, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_BORED, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_CRY, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_DISDAIN, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_EMBARRASSED, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_FROWN, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_KISS, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_LAUGH, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_OPEN_MOUTH, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_REPULSED, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_SAD, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_SHRUG, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_SMILE, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_SURPRISE, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_TONGUE_OUT, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_TOOTHSMILE, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_WINK, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EXPRESS_WORRY, LLEmote.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_FEMALE_RUN_NEW, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_FEMALE_WALK, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_FEMALE_WALK_NEW, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_RUN, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_RUN_NEW, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_STAND, LLKeyframeStandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_STAND_1, LLKeyframeStandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_STAND_2, LLKeyframeStandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_STAND_3, LLKeyframeStandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_STAND_4, LLKeyframeStandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_STANDUP, LLKeyframeFallMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_TURNLEFT, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_TURNRIGHT, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_WALK, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_WALK_NEW, LLKeyframeWalkMotion.create);

            // motions without a start/stop bit
            character.registerMotion(LLAnimationStates.ANIM_AGENT_BODY_NOISE, LLBodyNoiseMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_BREATHE_ROT, LLBreatheMotionRot.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_PHYSICS_MOTION, LLPhysicsMotionController.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EDITING, LLEditingMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_EYE, LLEyeMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_FEMALE_WALK, LLKeyframeWalkMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_FLY_ADJUST, LLFlyAdjustMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_HAND_MOTION, LLHandMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_HEAD_ROT, LLHeadRotMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_PELVIS_FIX, LLPelvisFixMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_SIT_FEMALE, LLKeyframeMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_TARGET, LLTargetingMotion.create);
            character.registerMotion(LLAnimationStates.ANIM_AGENT_WALK_ADJUST, LLWalkAdjustMotion.create);

            // CF-CUT(LIBRARY): the rest of initInstance (createMotion(CUSTOMIZE / CUSTOMIZE_DONE), the
            // stopCurrentAnimations / resetAnimations reset, and FIRE-22135's remove + re-register + start of
            // ANIM_AGENT_PHYSICS_MOTION) is the caller's: it needs the agent and the character's start-up order.
        }
    }
}
