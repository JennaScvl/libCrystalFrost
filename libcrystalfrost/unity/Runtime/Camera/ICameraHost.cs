// Part of libcrystalfrost (LGPL 2.1). Everything the camera port reads from outside its own classes, and every
// library-side effect it triggers, one member per Firestorm call (named after it). Positions are in the agent frame
// (SL axes, relative to the agent's region) unless "Global". Object ids are the library's object keys (0 = none).

namespace CrystalFrost.Runtime.Camera
{
    public interface ICameraHost
    {
        // ---- session / agent (the library's LLAgent, LLWorld) -------------------------------------------------------

        /// <summary>gDisconnected.</summary>
        bool IsDisconnected { get; }
        /// <summary>gTeleportDisplay: LLAppViewer::idle() returns before the agent and camera update while a teleport's
        /// progress screen shows (teleport state neither NONE nor LOCAL).</summary>
        bool TeleportDisplay { get; }
        /// <summary>gAgent.isGodlike().</summary>
        bool IsGodlike { get; }
        /// <summary>gAgent.mAgentOriginGlobal (getPosAgentFromGlobal / getPosGlobalFromAgent).</summary>
        LLVector3d AgentOriginGlobal { get; }
        /// <summary>gAgent.getID() / gAgentAvatarp->mID (as the agent avatar's object key).</summary>
        ulong AgentAvatarId { get; }
        /// <summary>gAgent.rotateGrabbed(): a script took the yaw controls.</summary>
        bool RotateGrabbed { get; }
        /// <summary>gAgent.getControlFlags().</summary>
        uint GetControlFlags();
        /// <summary>gAgent.setControlFlags(mask) (moveYaw / movePitch).</summary>
        void SetControlFlags(uint mask);
        /// <summary>LLWorld::resolveLandHeightGlobal(pos).</summary>
        float ResolveLandHeightGlobal(LLVector3d pos_global);
        /// <summary>LLWorld::getRegionFromPosAgent(pos) (else gAgent.getRegion())->getWaterHeight(), 0 without a region
        /// (LLViewerCamera::updateCameraLocation's water clamp).</summary>
        float WaterHeightAtPosAgent(LLVector3 pos_agent);
        /// <summary>LLWorld::getRegionWidthInMeters().</summary>
        float RegionWidthInMeters { get; }
        /// <summary>LLWorld::getRegionFromPosGlobal(pos) &amp;&amp; regionp->canManageEstate().</summary>
        bool RegionCanManageEstateAtGlobal(LLVector3d pos_global);
        /// <summary>LLWorld::getLockedDrawDistance() (Aurora sim).</summary>
        bool LockedDrawDistance { get; }
        /// <summary>LLMemory::getSystemMemoryBudgetFactor().</summary>
        float SystemMemoryBudgetFactor { get; }

        // ---- the agent's avatar (gAgentAvatarp; the renderer's per-frame motion for positions) ----------------------

        /// <summary>isAgentAvatarValid().</summary>
        bool IsAgentAvatarValid { get; }
        /// <summary>gAgentAvatarp->mDrawable.notNull().</summary>
        bool AvatarHasDrawable { get; }
        /// <summary>gAgentAvatarp->isSitting().</summary>
        bool AvatarIsSitting { get; }
        /// <summary>gAgentAvatarp->getParent() (the seat; 0 = none).</summary>
        ulong AvatarGetParent { get; }
        /// <summary>gAgentAvatarp->getRoot() (the seat's root object while sitting).</summary>
        ulong AvatarGetRoot { get; }
        /// <summary>gAgentAvatarp->getRenderPosition() (LLVOAvatar's: drawable position + pelvis fixup, or seated).</summary>
        LLVector3 AvatarGetRenderPosition { get; }
        /// <summary>gAgentAvatarp->getRenderRotation().</summary>
        LLQuaternion AvatarGetRenderRotation { get; }
        /// <summary>gAgentAvatarp->getPositionAgent().</summary>
        LLVector3 AvatarGetPositionAgent { get; }
        /// <summary>gAgentAvatarp->getPosition() (parent-relative while sitting).</summary>
        LLVector3 AvatarGetPosition { get; }
        /// <summary>gAgentAvatarp->getRotation() (parent-relative while sitting).</summary>
        LLQuaternion AvatarGetRotation { get; }
        /// <summary>gAgentAvatarp->mDrawable->getRotation() (getReferenceUpVector in mouselook).</summary>
        LLQuaternion AvatarDrawableGetRotation { get; }
        /// <summary>gAgentAvatarp->getVelocity() (gAgent.getVelocity()).</summary>
        LLVector3 AvatarGetVelocity { get; }
        /// <summary>gAgentAvatarp->mRoot->getWorldPosition().</summary>
        LLVector3 AvatarRootWorldPosition { get; }
        /// <summary>gAgentAvatarp->getHoverOffset().</summary>
        LLVector3 AvatarGetHoverOffset { get; }
        /// <summary>gAgentAvatarp->mHeadp->getWorldPosition().</summary>
        LLVector3 AvatarHeadWorldPosition { get; }
        /// <summary>gAgentAvatarp->mHeadOffset.</summary>
        LLVector3 AvatarHeadOffset { get; }
        /// <summary>gAgentAvatarp->updateHeadOffset(), then mHeadOffset (seated mouselook).</summary>
        LLVector3 AvatarUpdateHeadOffset();
        /// <summary>gAgentAvatarp->hasPelvisFixup(fixup).</summary>
        bool AvatarHasPelvisFixup(out float fixup);
        /// <summary>gAgentAvatarp->mInAir.</summary>
        bool AvatarInAir { get; }
        /// <summary>gAgentAvatarp->mTimeInAir.getElapsedTimeF32().</summary>
        float AvatarTimeInAir { get; }
        /// <summary>LLVOAvatar::sVisibleInFirstPerson.</summary>
        bool VisibleInFirstPerson { get; }

        // ---- objects (gObjectList.findObject(id) and LLViewerObject queries) -----------------------------------------

        /// <summary>gObjectList.findObject(id) != NULL.</summary>
        bool ObjectFind(ulong id);
        /// <summary>object->isDead() (true for an object the library no longer has).</summary>
        bool ObjectIsDead(ulong id);
        /// <summary>object->isMesh().</summary>
        bool ObjectIsMesh(ulong id);
        /// <summary>object->mDrawable.notNull().</summary>
        bool ObjectHasDrawable(ulong id);
        /// <summary>object->mDrawable->isActive().</summary>
        bool ObjectDrawableIsActive(ulong id);
        /// <summary>object->isAvatar().</summary>
        bool ObjectIsAvatar(ulong id);
        /// <summary>object->isAttachment().</summary>
        bool ObjectIsAttachment(ulong id);
        /// <summary>object->isHUDAttachment().</summary>
        bool ObjectIsHUDAttachment(ulong id);
        /// <summary>object->permYouOwner().</summary>
        bool ObjectPermYouOwner(ulong id);
        /// <summary>LLVOAvatar::findAvatarFromAttachment(object)->isSelf().</summary>
        bool ObjectIsSelfAttachment(ulong id);
        /// <summary>object->getParent() (0 = none).</summary>
        ulong ObjectGetParent(ulong id);
        /// <summary>object->flagCameraDecoupled().</summary>
        bool ObjectFlagCameraDecoupled(ulong id);
        /// <summary>object->getRenderPosition() (agent frame; the renderer's per-frame motion).</summary>
        LLVector3 ObjectGetRenderPosition(ulong id);
        /// <summary>object->getRenderRotation().</summary>
        LLQuaternion ObjectGetRenderRotation(ulong id);
        /// <summary>object->getScale().</summary>
        LLVector3 ObjectGetScale(ulong id);
        /// <summary>object->getPositionAgent().</summary>
        LLVector3 ObjectGetPositionAgent(ulong id);
        /// <summary>object->getPositionGlobal().</summary>
        LLVector3d ObjectGetPositionGlobal(ulong id);

        // ---- selection, tools, window, keyboard ------------------------------------------------------------------------

        /// <summary>LLSelectMgr: selection->getObjectCount() &amp;&amp; selection->getSelectType() == SELECT_TYPE_HUD.</summary>
        bool IsHudSelection { get; }
        /// <summary>LLToolMgr::getInstance()->inBuildMode().</summary>
        bool InBuildMode { get; }
        /// <summary>LLToolMgr::getCurrentTool()->getName() == "Camera".</summary>
        bool CurrentToolIsCamera { get; }
        /// <summary>LLToolMgr::getBaseTool() == LLToolCamera::getInstance().</summary>
        bool BaseToolIsCamera { get; }
        /// <summary>gViewerWindow->getLeftMouseDown().</summary>
        bool LeftMouseDown { get; }
        /// <summary>gViewerWindow->getLastPick().mObjectID.</summary>
        ulong LastPickObjectId { get; }
        /// <summary>gKeyboard->currentMask(true).</summary>
        uint KeyboardCurrentMask { get; }
        /// <summary>gViewerWindow->getWorldViewRectScaled() (its width is getWorldViewWidthScaled()).</summary>
        LLRect WorldViewRectScaled { get; }
        /// <summary>gViewerWindow->getWorldViewAspectRatio().</summary>
        float WorldViewAspectRatio { get; }
        /// <summary>gFocusMgr.getAppHasFocus().</summary>
        bool AppHasFocus { get; }

        // ---- settings (gSavedSettings, by name) -----------------------------------------------------------------------

        bool DisableCameraConstraints { get; }
        bool FSResetCameraOnMovement { get; }
        bool FreezeTime { get; }
        float CameraPositionSmoothing { get; }
        float DynamicCameraStrength { get; }
        bool HoverHeightAffectsCamera { get; }
        bool FSDisableMouseWheelCameraZoom { get; }
        bool EnableMouselook { get; }
        float ZoomTime { get; }
        LLVector3 CameraOffsetRearView { get; }
        LLVector3d FocusOffsetRearView { get; }
        float CameraOffsetScale { get; }
        /// <summary>RLVa's declared CameraOffsetRLVaView control (@setcam_eyeoffset).</summary>
        LLVector3 CameraOffsetRLVaView { get; }
        /// <summary>RLVa's declared FocusOffsetRLVaView control (@setcam_focusoffset).</summary>
        LLVector3d FocusOffsetRLVaView { get; }
        /// <summary>RLVa's declared CameraOffsetScaleRLVa control (@setcam_eyeoffsetscale).</summary>
        float CameraOffsetScaleRLVa { get; }
        LLVector3 CameraOffsetBuild { get; }
        ECameraPreset CameraPresetType { get; }
        bool TrackFocusObject { get; }
        float RenderFarClip { get; }
        float HUDScaleFactor { get; }
        float MouseSensitivity { get; }
        bool InvertMouse { get; }
        bool FSDrawDistanceVRAMOptimization { get; }
        /// <summary>gAgentAvatarp->findMotion(ANIM_AGENT_CUSTOMIZE)->getDuration(), or negative without the motion.</summary>
        float CustomizeTurnMotionDuration { get; }

        // ---- RLVa (RlvActions / gRlvHandler) ---------------------------------------------------------------------------

        /// <summary>RlvActions::isRlvEnabled() (rlv_handler_t::isEnabled()).</summary>
        bool RlvIsEnabled { get; }
        /// <summary>gRlvHandler.hasBehaviour(RLV_BHVR_SETCAM_UNLOCK).</summary>
        bool RlvHasBehaviourSetcamUnlock { get; }
        /// <summary>RlvActions::isCameraDistanceClamped().</summary>
        bool RlvIsCameraDistanceClamped { get; }
        /// <summary>RlvActions::getCameraAvatarDistanceLimits(min, max).</summary>
        bool RlvGetCameraAvatarDistanceLimits(out float min, out float max);
        /// <summary>RlvActions::getCameraOriginDistanceLimits(min, max).</summary>
        bool RlvGetCameraOriginDistanceLimits(out float min, out float max);
        /// <summary>RlvActions::getCameraFOVLimits(min, max).</summary>
        bool RlvGetCameraFOVLimits(out float min, out float max);
        /// <summary>RlvActions::canChangeToMouselook().</summary>
        bool RlvCanChangeToMouselook { get; }
        /// <summary>RlvActions::canStand().</summary>
        bool RlvCanStand { get; }

        // ---- hooks: library-side effects the camera triggers -----------------------------------------------------------

        /// <summary>gAgent.setShowAvatar(show) (called every updateCamera(), as Firestorm does).</summary>
        void SetShowAvatar(bool show);
        /// <summary>gAgent.endAnimationUpdateUI()'s library side, called once per transition (mode != last mode) before
        /// the camera's own parts run: the UI of the mode left and entered (menus, toolbars, chat bar, gun hold/aim
        /// animations, look-at clears, toolsets, the appearance pause) and updateAttachmentVisibility(mode).</summary>
        void EndAnimationUpdateUI();
        /// <summary>gAgentAvatarp->updateAttachmentVisibility(camera_mode) during a transition.</summary>
        void AvatarUpdateAttachmentVisibility(ECameraMode camera_mode);
        /// <summary>LLAgentCamera::updateLookAt(mouse_x, mouse_y): the head look-at HUD effect, from the agent frame
        /// and the camera (in LLAgent::updateAgentPosition's place).</summary>
        void UpdateLookAt(int mouse_x, int mouse_y);
        /// <summary>LLAgentCamera::setLookAt(target_type, object, position): the look-at HUD effect.</summary>
        bool SetLookAt(ELookAtType target_type, ulong @object, LLVector3 position);
        /// <summary>The visible-in-first-person mouselook block of updateCamera() (SL-315: the pelvis offset so the head
        /// is at the camera, updateWorldMatrixChildren, attachments' updateMoveNormalAsync), given the camera position.</summary>
        void MouselookSkeletonUpdate(LLVector3 camera_position_agent);
        /// <summary>resetView()'s library side: stopAutoPilot, unhighlight / attachment deselect, hiding menus; with
        /// change_camera the build floater, the basic toolset and showCursor; AllowSelectAvatar's override reset.</summary>
        void ResetViewLibrary(bool reset_camera, bool change_camera, bool movement);
        /// <summary>The library side of changeCameraToMouselook / ThirdPerson / Follow / CustomizeAvatar (target): toolsets,
        /// AO, motions, the SL-315 pelvis reset, unpauseAnimation, AGENT_CONTROL_MOUSELOOK, focus, menus, standUp and the
        /// customize animation. mode_changed: the mode was not already target.</summary>
        void ChangeCameraModeLibrary(ECameraMode target, bool mode_changed);
        /// <summary>gSavedSettings.setVector3d("FocusOffsetRearView", v) (shift + scroll wheel).</summary>
        void SetFocusOffsetRearView(LLVector3d offset);
        /// <summary>gSavedSettings.setVector3("CameraOffsetRearView", v) (ctrl + scroll wheel).</summary>
        void SetCameraOffsetRearView(LLVector3 offset);

        // tools
        /// <summary>LLTool::handleMouseDown (tells the sim when a script took the left button).</summary>
        void ToolHandleMouseDown(int x, int y, uint mask);
        /// <summary>LLTool::handleMouseUp.</summary>
        void ToolHandleMouseUp(int x, int y, uint mask);
        /// <summary>gViewerWindow->pickAsync(x, y, mask, LLToolCamera::pickCallback, false, false, true): the library picks
        /// and calls CameraSystem.gToolCamera.pickCallback with the result.</summary>
        void PickAsync(int x, int y, uint mask);
        /// <summary>LLToolMgr::clearTransientTool().</summary>
        void ClearTransientTool();
        /// <summary>agent_push_forward(state) (right-hold mouse walk while mouse steering).</summary>
        void AgentPushForward(EKeystate state);
        /// <summary>LLToolPie's mouse-steer grab point blob (LLHUDEffectBlob) at the pivot.</summary>
        void ShowSteerGrabPoint(LLVector3d pos_global);
        /// <summary>gViewerWindow->hideCursor().</summary>
        void HideCursor();
        /// <summary>gViewerWindow->showCursor().</summary>
        void ShowCursor();
        /// <summary>gViewerWindow->moveCursorToCenter().</summary>
        void MoveCursorToCenter();
        /// <summary>LLUI::setMousePositionScreen(x, y).</summary>
        void SetMousePositionScreen(int x, int y);
        /// <summary>gViewerWindow->setCursor(cursor).</summary>
        void SetCursor(ECursorType cursor);
        /// <summary>gViewerWindow->getWindow()->setMouseClipping(clip).</summary>
        void SetMouseClipping(bool clip);
    }
}
