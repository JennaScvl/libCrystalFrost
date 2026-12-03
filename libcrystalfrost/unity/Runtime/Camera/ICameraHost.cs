// Part of libcrystalfrost (LGPL 2.1). Everything the camera port reads from outside its own classes, and every

namespace CrystalFrost.Runtime.Camera
{
    public interface ICameraHost
    {

        bool IsDisconnected { get; }
        bool TeleportDisplay { get; }
        bool IsGodlike { get; }
        LLVector3d AgentOriginGlobal { get; }
        ulong AgentAvatarId { get; }
        bool RotateGrabbed { get; }
        uint GetControlFlags();
        void SetControlFlags(uint mask);
        float ResolveLandHeightGlobal(LLVector3d pos_global);
        float WaterHeightAtPosAgent(LLVector3 pos_agent);
        float RegionWidthInMeters { get; }
        bool RegionCanManageEstateAtGlobal(LLVector3d pos_global);
        bool LockedDrawDistance { get; }
        float SystemMemoryBudgetFactor { get; }


        bool IsAgentAvatarValid { get; }
        bool AvatarHasDrawable { get; }
        bool AvatarIsSitting { get; }
        ulong AvatarGetParent { get; }
        ulong AvatarGetRoot { get; }
        LLVector3 AvatarGetRenderPosition { get; }
        LLQuaternion AvatarGetRenderRotation { get; }
        LLVector3 AvatarGetPositionAgent { get; }
        LLVector3 AvatarGetPosition { get; }
        LLQuaternion AvatarGetRotation { get; }
        LLQuaternion AvatarDrawableGetRotation { get; }
        LLVector3 AvatarGetVelocity { get; }
        LLVector3 AvatarRootWorldPosition { get; }
        LLVector3 AvatarGetHoverOffset { get; }
        LLVector3 AvatarHeadWorldPosition { get; }
        LLVector3 AvatarHeadOffset { get; }
        LLVector3 AvatarUpdateHeadOffset();
        bool AvatarHasPelvisFixup(out float fixup);
        bool AvatarInAir { get; }
        float AvatarTimeInAir { get; }
        bool VisibleInFirstPerson { get; }


        bool ObjectFind(ulong id);
        bool ObjectIsDead(ulong id);
        bool ObjectIsMesh(ulong id);
        bool ObjectHasDrawable(ulong id);
        bool ObjectDrawableIsActive(ulong id);
        bool ObjectIsAvatar(ulong id);
        bool ObjectIsAttachment(ulong id);
        bool ObjectIsHUDAttachment(ulong id);
        bool ObjectPermYouOwner(ulong id);
        bool ObjectIsSelfAttachment(ulong id);
        ulong ObjectGetParent(ulong id);
        bool ObjectFlagCameraDecoupled(ulong id);
        LLVector3 ObjectGetRenderPosition(ulong id);
        LLQuaternion ObjectGetRenderRotation(ulong id);
        LLVector3 ObjectGetScale(ulong id);
        LLVector3 ObjectGetPositionAgent(ulong id);
        LLVector3d ObjectGetPositionGlobal(ulong id);


        bool IsHudSelection { get; }
        bool InBuildMode { get; }
        bool CurrentToolIsCamera { get; }
        bool BaseToolIsCamera { get; }
        bool LeftMouseDown { get; }
        ulong LastPickObjectId { get; }
        uint KeyboardCurrentMask { get; }
        LLRect WorldViewRectScaled { get; }
        float WorldViewAspectRatio { get; }
        bool AppHasFocus { get; }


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
        LLVector3 CameraOffsetRLVaView { get; }
        LLVector3d FocusOffsetRLVaView { get; }
        float CameraOffsetScaleRLVa { get; }
        LLVector3 CameraOffsetBuild { get; }
        ECameraPreset CameraPresetType { get; }
        bool TrackFocusObject { get; }
        float RenderFarClip { get; }
        float HUDScaleFactor { get; }
        float MouseSensitivity { get; }
        bool InvertMouse { get; }
        bool FSDrawDistanceVRAMOptimization { get; }
        float CustomizeTurnMotionDuration { get; }


        bool RlvIsEnabled { get; }
        bool RlvHasBehaviourSetcamUnlock { get; }
        bool RlvIsCameraDistanceClamped { get; }
        bool RlvGetCameraAvatarDistanceLimits(out float min, out float max);
        bool RlvGetCameraOriginDistanceLimits(out float min, out float max);
        bool RlvGetCameraFOVLimits(out float min, out float max);
        bool RlvCanChangeToMouselook { get; }
        bool RlvCanStand { get; }


        void SetShowAvatar(bool show);
        void EndAnimationUpdateUI();
        void AvatarUpdateAttachmentVisibility(ECameraMode camera_mode);
        void UpdateLookAt(int mouse_x, int mouse_y);
        bool SetLookAt(ELookAtType target_type, ulong @object, LLVector3 position);
        void MouselookSkeletonUpdate(LLVector3 camera_position_agent);
        void ResetViewLibrary(bool reset_camera, bool change_camera, bool movement);
        void ChangeCameraModeLibrary(ECameraMode target, bool mode_changed);
        void SetFocusOffsetRearView(LLVector3d offset);
        void SetCameraOffsetRearView(LLVector3 offset);

        void ToolHandleMouseDown(int x, int y, uint mask);
        void ToolHandleMouseUp(int x, int y, uint mask);
        void PickAsync(int x, int y, uint mask);
        void ClearTransientTool();
        void AgentPushForward(EKeystate state);
        void ShowSteerGrabPoint(LLVector3d pos_global);
        void HideCursor();
        void ShowCursor();
        void MoveCursorToCenter();
        void SetMousePositionScreen(int x, int y);
        void SetCursor(ECursorType cursor);
        void SetMouseClipping(bool clip);
    }
}
