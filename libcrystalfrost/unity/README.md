# Crystal Frost Runtime (LGPL 2.1)

Firestorm viewer code translated to C# so that Unity's main thread can run it every
render frame, decoupled from libcrystalfrost's own (slower) frame loop. It is part of
libcrystalfrost and shares its license (LGPL 2.1, see LICENSE.txt); it is kept outside the
proprietary Unity project so that project can stay closed.

Rules:
- Translations keep Firestorm's names and logic, function for function, with the
  source file named in each comment. Deviations are marked `CF-DEVIATION`.
- It depends on nothing in the Unity project. Its inputs are libcrystalfrost's C API
  records (mirrored here as blittable structs, see `Motion/MotionRecords.cs`).
- Everything is in Firestorm's own frame (SL axes, region-relative); the renderer
  converts the results to its own space.

Contents:
- `LLMath.cs`: the parts of llmath the ports use (LLVector3, LLVector3d, LLQuaternion).
- `Motion/`: per-frame object and avatar motion (LLViewerObject::idleUpdate,
  LLDrawable::updateXform damping, LLVOAvatar::updateRootPositionAndRotation).
- `Character/Motions/`: Firestorm's procedural avatar motions on the animation core
  (`Character/`): LLHeadRotMotion + LLEyeMotion, LLEditingMotion + LLJointSolverRP3,
  LLTargetingMotion, LLKeyframeWalkMotion + LLWalkAdjustMotion + LLFlyAdjustMotion,
  LLKeyframeStandMotion, LLKeyframeFallMotion, LLHandMotion, LLEmote, LLBodyNoiseMotion,
  LLBreatheMotionRot, LLPelvisFixMotion, LLPhysicsMotionController, plus the llmath /
  noise helpers they call (`LLMotionMath.cs`). `Character/LLMotionRegistrations.cs` is
  LLVOAvatar::initInstance's registerMotion list. Everything they read from the world, and
  every visual-param (morph) write, goes through `ICharacterHost`; visual param
  descriptions through `ILLVisualParamInfo` (`Character/LLVisualParamInfo.cs`).
  Animation data that Firestorm passes as pointers ("LookAtPoint", "PointAtPoint",
  "Walk Speed", "Hand Pose", ...) is `StrongBox<T>`. Cuts are marked `CF-CUT(<CATEGORY>)`.
