// Part of libcrystalfrost (LGPL 2.1). Firestorm's per-frame motion of objects and avatars between server updates, run
// on the renderer's frames instead of libcrystalfrost's. Translated from:
//   llviewerobject.cpp   LLViewerObject::idleUpdate, interpolateLinearMotion, applyAngularVelocity, updateDrawable
//   lldrawable.cpp       LLDrawable::updateXform, updateMoveDamped / updateMoveUndamped (OBJECT_DAMPING_TIME_CONSTANT)
//   llcriticaldamp.cpp   LLSmoothInterpolation::getInterpolant
//   llvoavatar.cpp       LLVOAvatar::idleUpdate (drawable and interpolation order), updateCharacter (gating, speed,
//                        ground sit), computeNeedsUpdate, updateRootPositionAndRotation, updateOrientation,
//                        getRenderPosition
// The state each starts from comes from libcrystalfrost (CF_EVENT_OBJECT_MOTION / AVATAR_ROOTS / MOTION_REGIONS /
// LAND_HEIGHTS): the server updates the library applied, which the library itself keeps running at its own rate.
// Everything here is in Firestorm's frame: SL axes, the agent frame (relative to the agent's region) for render poses.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Motion
{
    /// <summary>One object (a linkset root drawable, or an avatar) as LLViewerObject and its LLDrawable hold it.</summary>
    public sealed class MotionObject
    {
        public ulong Key;
        public ulong RegionHandle;
        public LLVector3 Position;          // getPositionRegion(), or getPosition() (parent-relative) if Child
        public LLQuaternion Rotation;       // getRotation()
        public LLVector3 Velocity;
        public LLVector3 Acceleration;
        public LLVector3 AngularVelocity;
        public LLVector3 Scale;
        public uint Flags;
        public double LastInterpUpdateSecs;
        public double LastMessageUpdateSecs;
        public double RegionCrossExpire;
        public float RotTime;
        public LLQuaternion AngularVelocityRot = LLQuaternion.DEFAULT;
        public bool Moved;                  // isChanged(MOVED)

        // LLDrawable (mXform: agent frame for a root, parent-relative for a child)
        public LLVector3 DrawablePosition;
        public LLQuaternion DrawableRotation;
        public LLVector3 CurrentScale;
        public bool OnMoveList;
        public bool MoveDamped;
        public bool RenderChanged;          // the drawable moved this frame

        public bool Is(uint flag) => (Flags & flag) != 0;
    }

    /// <summary>What LLVOAvatar's root update reads besides its object (cf_avatar_root), and its own state.</summary>
    public sealed class MotionAvatar
    {
        public ulong Id;
        public CfAvatarRootData Data;
        public bool HasData;

        // LLVOAvatar state
        public double TimeLast;             // mTimeLast (mAnimTimer seconds)
        public float SpeedAccum;            // mSpeedAccum
        public bool Turning;                // mTurning
        public double LastUpdateTime;       // for computeNeedsUpdate's MAX_IMPOSTOR_INTERVAL
        public bool RootValid;
        public LLVector3 RootPosition;      // mRoot world position (agent frame)
        public LLQuaternion RootRotation;   // mRoot world rotation
    }

    /// <summary>cf_avatar_root, unpacked.</summary>
    public struct CfAvatarRootData
    {
        public ulong SeatKey;
        public uint Flags;
        public int UpdatePeriod;
        public uint IdByte;
        public float HoverWeight;
        public float BodySizeZ;
        public float PelvisToFoot;
        public float PelvisFixup;
        public float JellyOffsetZ;
        public LLVector3 HoverOffset;
        public LLVector3 AgentAt;
        public LLVector3 AgentUp;
        public LLVector3 CameraAt;
        public LLQuaternion RootRotation;
        public LLVector3 SeatPosition;
        public LLQuaternion SeatRotation;

        public bool Is(uint flag) => (Flags & flag) != 0;
    }

    public sealed class MotionSimulation
    {
        // llviewerobject.cpp / lldrawable.cpp / llvoavatar.cpp constants
        private const float PHYSICS_TIMESTEP = 1f / 45f;
        private const float MIN_INTERPOLATE_DISTANCE_SQUARED = 0.001f * 0.001f;
        private const float MAX_INTERPOLATE_DISTANCE_SQUARED = 10f * 10f;
        private const float OBJECT_DAMPING_TIME_CONSTANT = 0.06f;
        private const float DELTA_TIME_MIN = 0.01f;
        private const float DELTA_TIME_MAX = 0.2f;
        private const float PELVIS_LAG_FLYING = 0.22f;
        private const float PELVIS_LAG_WALKING = 0.4f;
        private const float PELVIS_LAG_MOUSELOOK = 0.15f;
        private const float MOUSELOOK_PELVIS_FOLLOW_FACTOR = 0.5f;
        private const float MAX_IMPOSTOR_INTERVAL = 4.0f;

        public readonly MotionWorld World = new();

        private readonly Dictionary<ulong, MotionObject> _objects = new();
        private readonly Dictionary<ulong, MotionAvatar> _avatars = new();
        private readonly List<MotionObject> _objectList = new();
        private readonly List<ulong> _moved = new();
        private bool _listDirty;
        private double _lastFrameTime;
        private float _frameDelta;          // LLFrameTimer::getFrameDeltaTimeF32 / LLSmoothInterpolation's sTimeDelta
        private uint _frameCount;
        private LLVector3 _cameraAgent;

        /// <summary>Linkset keys whose drawn pose changed in the latest Step.</summary>
        public IReadOnlyList<ulong> MovedObjects => _moved;

        /// <summary>
        /// The frame count computeNeedsUpdate uses (LLDrawable::getCurrentFrame()), as of the latest Step: the renderer
        /// animation gates its motion updates by it so an avatar's root and pose update on the same frames.
        /// </summary>
        public uint FrameCount => _frameCount;

        // ---- input ------------------------------------------------------------------------------------------------

        /// <summary>CF_EVENT_OBJECT_MOTION: int32 count + count x cf_object_motion.</summary>
        public unsafe void ApplyObjectMotion(byte* data, int size)
        {
            if (size < 4)
            {
                return;
            }
            int count = *(int*)data;
            if (count < 0 || size != 4 + (long)count * CfObjectMotion.Size)
            {
                return;
            }
            var records = (CfObjectMotion*)(data + 4);
            for (int i = 0; i < count; ++i)
            {
                Apply(records + i);
            }
        }

        private unsafe void Apply(CfObjectMotion* r)
        {
            if ((r->Flags & MotionFlags.Removed) != 0)
            {
                Remove(r->Key);
                return;
            }
            bool created = false;
            if (!_objects.TryGetValue(r->Key, out MotionObject obj))
            {
                obj = new MotionObject { Key = r->Key };
                _objects[r->Key] = obj;
                _listDirty = true;
                created = true;
            }
            bool new_message = created || r->LastMessageTime != obj.LastMessageUpdateSecs;
            obj.RegionHandle = r->RegionHandle;
            obj.Position = RecordRead.V3(r->Position);
            obj.Rotation = RecordRead.Q(r->Rotation);
            obj.Velocity = RecordRead.V3(r->Velocity);
            obj.Acceleration = RecordRead.V3(r->Acceleration);
            obj.AngularVelocity = RecordRead.V3(r->AngularVelocity);
            obj.Scale = RecordRead.V3(r->Scale);
            obj.Flags = r->Flags;
            if (obj.Is(MotionFlags.Self))
            {
                SelfKey = r->Key;
            }
            obj.LastInterpUpdateSecs = r->LastInterpTime;
            obj.LastMessageUpdateSecs = r->LastMessageTime;
            if (new_message)
            {
                // processUpdateMessage(): "restart extrapolation clock on object update"
                obj.RegionCrossExpire = 0;
            }
            obj.Moved = true;
            if (created || obj.Is(MotionFlags.Selected) || obj.Is(MotionFlags.Child))
            {
                // Start from where the library's drawable is (and follow it while the library alone moves it).
                obj.DrawablePosition = RecordRead.V3(r->RenderPosition);
                obj.DrawableRotation = RecordRead.Q(r->RenderRotation);
                obj.CurrentScale = obj.Scale;
                obj.RenderChanged = true;
            }
        }

        /// <summary>CF_EVENT_AVATAR_ROOTS: int32 count + count x cf_avatar_root.</summary>
        public unsafe void ApplyAvatarRoots(byte* data, int size)
        {
            if (size < 4)
            {
                return;
            }
            int count = *(int*)data;
            if (count < 0 || size != 4 + (long)count * CfAvatarRoot.Size)
            {
                return;
            }
            var records = (CfAvatarRoot*)(data + 4);
            for (int i = 0; i < count; ++i)
            {
                CfAvatarRoot* r = records + i;
                if (!_avatars.TryGetValue(r->AvatarId, out MotionAvatar avatar))
                {
                    avatar = new MotionAvatar { Id = r->AvatarId };
                    _avatars[r->AvatarId] = avatar;
                }
                avatar.Data = new CfAvatarRootData
                {
                    SeatKey = r->SeatKey,
                    Flags = r->Flags,
                    UpdatePeriod = r->UpdatePeriod,
                    IdByte = r->IdByte,
                    HoverWeight = r->HoverWeight,
                    BodySizeZ = r->BodySizeZ,
                    PelvisToFoot = r->PelvisToFoot,
                    PelvisFixup = r->PelvisFixup,
                    JellyOffsetZ = r->JellyOffsetZ,
                    HoverOffset = RecordRead.V3(r->HoverOffset),
                    AgentAt = RecordRead.V3(r->AgentAt),
                    AgentUp = RecordRead.V3(r->AgentUp),
                    CameraAt = RecordRead.V3(r->CameraAt),
                    RootRotation = RecordRead.Q(r->RootRotation),
                    SeatPosition = RecordRead.V3(r->SeatPosition),
                    SeatRotation = RecordRead.Q(r->SeatRotation),
                };
                avatar.HasData = true;
            }
        }

        /// <summary>CF_EVENT_MOTION_REGIONS.</summary>
        public unsafe void ApplyRegions(byte* data, int size)
        {
            if (size < CfMotionRegions.Size)
            {
                return;
            }
            var header = (CfMotionRegions*)data;
            if (header->Count < 0 || size != CfMotionRegions.Size + (long)header->Count * CfMotionRegion.Size)
            {
                return;
            }
            World.ApplyRegions(header, (CfMotionRegion*)(data + CfMotionRegions.Size));
        }

        /// <summary>CF_EVENT_LAND_HEIGHTS.</summary>
        public unsafe void ApplyLandHeights(byte* data, int size)
        {
            if (size < CfLandHeights.Size)
            {
                return;
            }
            var header = (CfLandHeights*)data;
            if (header->Pitch <= 1 || size != CfLandHeights.Size + (long)header->Pitch * header->Pitch * sizeof(float))
            {
                return;
            }
            World.ApplyLandHeights(header, (float*)(data + CfLandHeights.Size));
        }

        /// <summary>The object (linkset matrix key or avatar id) is gone.</summary>
        public void Remove(ulong key)
        {
            if (key == SelfKey)
            {
                SelfKey = 0;
            }
            if (_objects.Remove(key))
            {
                _listDirty = true;
            }
            _avatars.Remove(key);
        }

        public void Clear()
        {
            _objects.Clear();
            _avatars.Clear();
            _objectList.Clear();
            _moved.Clear();
            _listDirty = false;
            SelfKey = 0;
        }

        // ---- output -----------------------------------------------------------------------------------------------

        /// <summary>
        /// A linkset's drawn pose (its root drawable, agent frame). False when the library draws it itself (selected,
        /// or not known here).
        /// </summary>
        public bool TryGetObjectRender(ulong key, out LLVector3 position, out LLQuaternion rotation)
        {
            if (_objects.TryGetValue(key, out MotionObject obj) && !obj.Is(MotionFlags.Avatar) && !obj.Is(MotionFlags.Selected))
            {
                position = obj.DrawablePosition;
                rotation = obj.DrawableRotation;
                return true;
            }
            position = default;
            rotation = LLQuaternion.DEFAULT;
            return false;
        }

        /// <summary>An avatar's mRoot (agent frame). False until known, or for an animated object's avatar.</summary>
        public bool TryGetAvatarRoot(ulong id, out LLVector3 position, out LLQuaternion rotation)
        {
            if (_avatars.TryGetValue(id, out MotionAvatar avatar) && avatar.RootValid)
            {
                position = avatar.RootPosition;
                rotation = avatar.RootRotation;
                return true;
            }
            position = default;
            rotation = LLQuaternion.DEFAULT;
            return false;
        }

        /// <summary>The agent's own avatar's key (its cf_object_motion with CF_MOTION_SELF), 0 until known.</summary>
        public ulong SelfKey { get; private set; }

        /// <summary>
        /// The agent's facing for the self avatar's updateOrientation() (gAgent.getAtAxis(), getReferenceUpVector(),
        /// LLViewerCamera's at axis) when the agent's facing runs on the renderer's frames (the renderer camera): set
        /// before Step. Without it the library's cf_avatar_root values are used, which only change at the library's rate.
        /// </summary>
        public bool SelfFacingOverride;
        public LLVector3 SelfAgentAt;
        public LLVector3 SelfAgentUp;
        public LLVector3 SelfCameraAt;

        /// <summary>An object (linkset matrix key or avatar id) as it is simulated, or false when not known here.</summary>
        public bool TryGetObject(ulong key, out MotionObject obj) => _objects.TryGetValue(key, out obj);

        /// <summary>An avatar's root state, or false when not known here.</summary>
        public bool TryGetAvatar(ulong id, out MotionAvatar avatar) => _avatars.TryGetValue(id, out avatar);

        /// <summary>
        /// LLVOAvatar::getRenderPosition() and LLViewerObject::getRenderRotation() of an avatar now: its drawable (plus
        /// the pelvis fixup) when it is a root, else getPosition() / getRotation() through its seat's render matrix.
        /// False when the avatar or (seated) its seat's linkset is not known here.
        /// </summary>
        public bool TryGetAvatarRender(ulong id, out LLVector3 position, out LLQuaternion rotation)
        {
            position = default;
            rotation = LLQuaternion.DEFAULT;
            if (!_objects.TryGetValue(id, out MotionObject obj))
            {
                return false;
            }
            _avatars.TryGetValue(id, out MotionAvatar avatar);
            if (!obj.Is(MotionFlags.Child))
            {
                position = avatar != null && avatar.HasData ? getRenderPosition(avatar, obj) : obj.DrawablePosition;
                rotation = obj.DrawableRotation;
                return true;
            }
            // getPosition() * mDrawable->getParent()->getRenderMatrix(); getRotation() * the parent's world rotation
            if (avatar == null || !avatar.HasData || !tryGetSeatFrame(avatar.Data, out LLVector3 seat_pos, out LLQuaternion seat_rot))
            {
                return false;
            }
            position = seat_pos + obj.Position * seat_rot;
            rotation = obj.Rotation * seat_rot;
            return true;
        }

        // The sat-on prim's world frame: relative to its linkset root's drawable, or as the library sent it (no active
        // linkset). False while that linkset's motion is not known here.
        private bool tryGetSeatFrame(in CfAvatarRootData d, out LLVector3 seat_pos, out LLQuaternion seat_rot)
        {
            if (d.SeatKey != 0 && _objects.TryGetValue(d.SeatKey, out MotionObject seat))
            {
                seat_pos = seat.DrawablePosition + d.SeatPosition * seat.DrawableRotation;
                seat_rot = d.SeatRotation * seat.DrawableRotation;
                return true;
            }
            if (d.SeatKey == 0)
            {
                seat_pos = d.SeatPosition;
                seat_rot = d.SeatRotation;
                return true;
            }
            seat_pos = default;
            seat_rot = LLQuaternion.DEFAULT;
            return false;
        }

        // ---- the frame --------------------------------------------------------------------------------------------

        /// <summary>
        /// One renderer frame at <paramref name="frame_time"/> (seconds on libcrystalfrost's frame clock), the camera at
        /// <paramref name="camera_agent"/> (agent frame): LLViewerObjectList::update's idleUpdate for every object, then
        /// LLPipeline::updateMove's drawable updates, then the avatars' roots (updateCharacter).
        /// </summary>
        public void Step(double frame_time, LLVector3 camera_agent)
        {
            _moved.Clear();
            _frameDelta = _lastFrameTime > 0.0 ? (float)Math.Max(0.0, frame_time - _lastFrameTime) : 0f;
            _lastFrameTime = frame_time;
            ++_frameCount;
            _cameraAgent = camera_agent;
            if (_listDirty)
            {
                _objectList.Clear();
                _objectList.AddRange(_objects.Values);
                _listDirty = false;
            }

            // Linksets: idleUpdate, then the pipeline's move list.
            foreach (MotionObject obj in _objectList)
            {
                if (obj.Is(MotionFlags.Avatar))
                {
                    continue;
                }
                idleUpdate(obj, frame_time);
                updateDrawable(obj);
            }
            foreach (MotionObject obj in _objectList)
            {
                if (obj.Is(MotionFlags.Avatar))
                {
                    continue;
                }
                if (obj.OnMoveList)
                {
                    updateMove(obj);
                }
                obj.Flags &= ~MotionFlags.New;
                if (obj.RenderChanged)
                {
                    obj.RenderChanged = false;
                    _moved.Add(obj.Key);
                }
            }

            // Avatars (LLVOAvatar::idleUpdate)
            foreach (MotionAvatar avatar in _avatars.Values)
            {
                if (!avatar.HasData || !_objects.TryGetValue(avatar.Id, out MotionObject obj))
                {
                    continue;
                }
                avatarIdleUpdate(avatar, obj, frame_time);
                obj.Flags &= ~MotionFlags.New;
            }
        }

        // ---- LLViewerObject ---------------------------------------------------------------------------------------

        // LLViewerObject::idleUpdate (and LLVOAvatar's variant: others keep their rotation)
        private void idleUpdate(MotionObject obj, double frame_time, bool keep_rotation = false)
        {
            if (!obj.Is(MotionFlags.Static) && World.VelocityInterpolate && !obj.Is(MotionFlags.Selected) && !obj.Is(MotionFlags.Child))
            {
                MotionRegion region = World.GetRegion(obj.RegionHandle);
                float time_dilation = region != null ? region.TimeDilation : 1.0f;
                float dt_raw = (float)(frame_time - obj.LastInterpUpdateSecs);
                float dt = time_dilation * dt_raw;

                LLQuaternion rotation = obj.Rotation;
                applyAngularVelocity(obj, dt);
                if (keep_rotation)
                {
                    obj.Rotation = rotation;
                }

                if (obj.Is(MotionFlags.Attachment))
                {
                    obj.LastInterpUpdateSecs = frame_time;
                    return;
                }
                interpolateLinearMotion(obj, region, frame_time, dt);
            }
        }

        // LLViewerObject::applyAngularVelocity
        private static void applyAngularVelocity(MotionObject obj, float dt)
        {
            obj.RotTime += dt;
            LLVector3 ang_vel = obj.AngularVelocity;
            float omega = ang_vel.magVecSquared();
            if (omega > 0.00001f)
            {
                omega = MathF.Sqrt(omega);
                float angle = omega * dt;
                ang_vel = ang_vel * (1f / omega);
                LLQuaternion dQ = LLQuaternion.AngleAxis(angle, ang_vel);
                obj.AngularVelocityRot = obj.AngularVelocityRot * dQ;
                obj.Rotation = obj.Rotation * dQ;
                obj.Moved = true;
            }
        }

        // LLViewerObject::interpolateLinearMotion
        private void interpolateLinearMotion(MotionObject obj, MotionRegion region, double frame_time, float dt)
        {
            double time_since_last_update = frame_time - obj.LastMessageUpdateSecs;
            if (time_since_last_update <= 0.0 || dt <= 0f)
            {
                return;
            }

            LLVector3 accel = obj.Acceleration;
            LLVector3 vel = obj.Velocity;

            if (World.MaxUpdateInterpolationTime <= 0.0)
            {
                // Old code path ... unbounded, simple interpolation
                if (!(accel.isExactlyZero() && vel.isExactlyZero()))
                {
                    LLVector3 pos = (vel + (0.5f * (dt - PHYSICS_TIMESTEP)) * accel) * dt;
                    obj.Position = pos + obj.Position;
                    obj.Velocity = vel + accel * dt;
                    obj.Moved = true;
                }
            }
            else if (!accel.isExactlyZero() || !vel.isExactlyZero())
            {
                LLVector3 new_pos = (vel + (0.5f * (dt - PHYSICS_TIMESTEP)) * accel) * dt;
                LLVector3 new_v = accel * dt;

                if (time_since_last_update > World.PhaseOutUpdateInterpolationTime && World.PhaseOutUpdateInterpolationTime > 0.0)
                {
                    // the circuit test (dead, blocked, or no packet for sPhaseOutUpdateInterpolationTime) is the library's
                    if (region != null && region.CircuitStale)
                    {
                        double time_since_last_interpolation = frame_time - obj.LastInterpUpdateSecs;
                        double phase_out;
                        if (time_since_last_update > World.MaxUpdateInterpolationTime)
                        {
                            phase_out = 0.0;
                        }
                        else if (obj.LastInterpUpdateSecs - obj.LastMessageUpdateSecs > World.PhaseOutUpdateInterpolationTime)
                        {
                            phase_out = (World.MaxUpdateInterpolationTime - time_since_last_update)
                                      / (World.MaxUpdateInterpolationTime - time_since_last_interpolation);
                        }
                        else
                        {
                            phase_out = (World.MaxUpdateInterpolationTime - time_since_last_update)
                                      / (World.MaxUpdateInterpolationTime - World.PhaseOutUpdateInterpolationTime);
                        }
                        phase_out = LLMathConst.llclamp(phase_out, 0.0, 1.0);
                        new_pos = new_pos * (float)phase_out;
                        new_v = new_v * (float)phase_out;
                    }
                }

                new_pos = new_pos + obj.Position;
                new_v = new_v + vel;

                if (region == null)
                {
                    // CF-DEVIATION: Firestorm always has the object's region; without it, no clamps
                    obj.Position = new_pos;
                    obj.Velocity = new_v;
                    obj.Moved = true;
                    obj.LastInterpUpdateSecs = frame_time;
                    return;
                }

                // Clamp interpolated position to minimum underground and maximum region height
                LLVector3d new_pos_global = region.getPosGlobalFromRegion(new_pos);
                float min_height;
                if (obj.Is(MotionFlags.Avatar))
                {
                    min_height = World.resolveLandHeightGlobal(new_pos_global);
                    min_height += 0.5f * obj.Scale.Z;
                }
                else
                {
                    min_height = World.getMinAllowedZ(obj.Scale, new_pos_global);
                    if (!World.NoFlyHeightLimit)
                    {
                        new_pos.Z = MathF.Min(World.RegionMaxHeight, new_pos.Z);
                    }
                }
                new_pos.Z = MathF.Max(min_height, new_pos.Z);

                // Check to see if it's going off the region
                var temp = new LLVector3(new_pos.X, new_pos.Y, 0f);
                if (temp.clamp(0f, region.Width))
                {
                    LLVector3d old_pos_global = region.getPosGlobalFromRegion(obj.Position);
                    new_pos_global = region.getPosGlobalFromRegion(new_pos);
                    LLVector3d clip_pos_global = World.clipToVisibleRegions(old_pos_global, new_pos_global);
                    if (!clip_pos_global.Equals(new_pos_global))
                    {
                        // Hit an edge where there is no region to enter: stop
                        new_pos = region.getPosRegionFromGlobal(clip_pos_global);
                        new_v = LLVector3.zero;
                        obj.Acceleration = LLVector3.zero;
                    }
                    else if (World.RegionCrossingMovementFix == 1)
                    {
                        // FIRE-24184 (FSExperimentalRegionCrossingMovementFix, off by default).
                        // CF-DEVIATION: the library's RegionCrossExtrapolate (mExtrap) is not mirrored here: its time
                        // limit is taken as sMaxRegionCrossingInterpolationTime and ismovingssaton() as false.
                        if (obj.RegionCrossExpire == 0)
                        {
                            obj.RegionCrossExpire = frame_time + World.MaxRegionCrossingInterpolationTime;
                            obj.Acceleration = LLVector3.zero;
                        }
                        else if (frame_time > obj.RegionCrossExpire)
                        {
                            new_v = LLVector3.zero;
                            obj.RegionCrossExpire = 0;
                        }
                    }
                }
                else
                {
                    obj.RegionCrossExpire = 0;
                }

                obj.Position = new_pos;
                obj.Velocity = new_v;
                obj.Moved = true;
            }

            obj.LastInterpUpdateSecs = frame_time;
        }

        // LLViewerObject::updateDrawable(false): onto the move list, damped or not (roots only here)
        private static void updateDrawable(MotionObject obj)
        {
            if (!obj.Moved || obj.OnMoveList)
            {
                return;
            }
            bool damped_motion = !obj.Is(MotionFlags.Selected)
                              && obj.Is(MotionFlags.Volume)
                              && obj.Velocity.isExactlyZero()
                              && !obj.Is(MotionFlags.New);
            obj.OnMoveList = true;
            obj.MoveDamped = damped_motion;
        }

        // LLDrawable::updateMove -> updateMoveDamped / updateMoveUndamped
        private void updateMove(MotionObject obj)
        {
            float dist_squared = updateXform(obj, !obj.MoveDamped, targetAgent(obj));
            if (!obj.MoveDamped || dist_squared == 0.0f)
            {
                obj.OnMoveList = false;
                obj.Moved = false;
            }
        }

        private LLVector3 targetAgent(MotionObject obj)
        {
            if (obj.Is(MotionFlags.Child))
            {
                return obj.Position;
            }
            MotionRegion region = World.GetRegion(obj.RegionHandle);
            if (region == null)
            {
                return obj.DrawablePosition;
            }
            return World.getPosAgentFromGlobal(region.getPosGlobalFromRegion(obj.Position));
        }

        // LLSmoothInterpolation::getInterpolant
        private float getInterpolant(float time_constant)
        {
            if (time_constant == 0f)
            {
                return 1f;
            }
            return LLMathConst.llclamp(1f - MathF.Pow(2f, -_frameDelta / time_constant), 0f, 1f);
        }

        // LLDrawable::updateXform (the parts that set the transform; the pipeline rebuild flags are the library's).
        // CF-DEVIATION: isVisible() is taken as true (the library culls; the renderer only draws what it says is visible).
        private float updateXform(MotionObject obj, bool undamped, LLVector3 target_pos)
        {
            bool damped = !undamped;
            LLVector3 old_pos = obj.DrawablePosition;
            LLQuaternion old_rot = obj.DrawableRotation;
            LLQuaternion target_rot = obj.Rotation;
            LLVector3 target_scale = obj.Scale;
            LLVector3 old_scale = obj.CurrentScale;

            float dist_squared = 0f;
            float camdist = (old_pos - _cameraAgent).length();
            float camdist2 = camdist * camdist;

            if (damped)
            {
                float lerp_amt = LLMathConst.llclamp(getInterpolant(OBJECT_DAMPING_TIME_CONSTANT), 0f, 1f);
                LLVector3 new_pos = LLVector3.lerp(old_pos, target_pos, lerp_amt);
                dist_squared = LLVector3.dist_vec_squared(new_pos, target_pos);

                LLQuaternion new_rot = LLQuaternion.nlerp(lerp_amt, old_rot, target_rot);
                dist_squared += (1f - LLQuaternion.dot(new_rot, target_rot)) * 10f;

                LLVector3 new_scale = LLVector3.lerp(old_scale, target_scale, lerp_amt);
                dist_squared += LLVector3.dist_vec_squared(new_scale, target_scale);

                if (dist_squared >= MIN_INTERPOLATE_DISTANCE_SQUARED * camdist2
                    && dist_squared <= MAX_INTERPOLATE_DISTANCE_SQUARED)
                {
                    target_pos = new_pos;
                    target_rot = new_rot;
                    target_scale = new_scale;
                }
                else if (obj.AngularVelocity.isExactlyZero())
                {
                    // snap to final position (only if no target omega is applied)
                    dist_squared = 0.0f;
                }
            }

            obj.CurrentScale = target_scale;
            if (!old_pos.Equals(target_pos) || old_rot.X != target_rot.X || old_rot.Y != target_rot.Y
                || old_rot.Z != target_rot.Z || old_rot.W != target_rot.W)
            {
                obj.RenderChanged = true;
            }
            obj.DrawablePosition = target_pos;
            obj.DrawableRotation = target_rot;
            return dist_squared;
        }

        // ---- LLVOAvatar -------------------------------------------------------------------------------------------

        // LLVOAvatar::idleUpdate: the drawable (damped, toward where the object is before this frame's interpolation),
        // the object's interpolation (others keep their rotation), then updateCharacter.
        private void avatarIdleUpdate(MotionAvatar avatar, MotionObject obj, double frame_time)
        {
            CfAvatarRootData d = avatar.Data;
            if (d.Is(AvatarRootFlags.Control))
            {
                avatar.RootValid = false;   // follows its volume (matchVolumeTransform): the library's
                return;
            }
            bool self = obj.Is(MotionFlags.Self);
            bool on_object = d.Is(AvatarRootFlags.OnObject);

            // force asynchronous drawable update (the seat's drawable was updated with the linksets)
            if (!on_object && !obj.Is(MotionFlags.Child))
            {
                updateXform(obj, false, targetAgent(obj));
            }

            idleUpdate(obj, frame_time, keep_rotation: !self);
            updateCharacter(avatar, obj, frame_time, self);
        }

        // LLVOAvatar::computeNeedsUpdate (the frame-count and max-interval parts)
        private bool computeNeedsUpdate(MotionAvatar avatar, double frame_time)
        {
            int period = Math.Max(1, avatar.Data.UpdatePeriod);
            bool needs_update_by_frame_count = (_frameCount + avatar.Data.IdByte) % (uint)period == 0;
            bool needs_update_by_max_time = frame_time - avatar.LastUpdateTime > MAX_IMPOSTOR_INTERVAL;
            return needs_update_by_frame_count || needs_update_by_max_time;
        }

        // LLVOAvatar::updateCharacter: the root position and rotation parts
        private void updateCharacter(MotionAvatar avatar, MotionObject obj, double frame_time, bool self)
        {
            if (!computeNeedsUpdate(avatar, frame_time) && !self && avatar.RootValid)
            {
                return;
            }
            avatar.LastUpdateTime = frame_time;

            CfAvatarRootData d = avatar.Data;
            LLVector3 xyVel = obj.Velocity;
            xyVel.Z = 0.0f;
            float speed = xyVel.length();
            bool was_sit_ground_constrained = d.Is(AvatarRootFlags.GroundSit);

            updateRootPositionAndRotation(avatar, obj, speed, was_sit_ground_constrained, frame_time, self);

            // Special handling for sitting on ground.
            if (!d.Is(AvatarRootFlags.OnObject) && (d.Is(AvatarRootFlags.Sitting) || was_sit_ground_constrained))
            {
                float off_z = d.HoverOffset.Z;
                if (off_z != 0.0f)
                {
                    avatar.RootPosition.Z += off_z;
                }
            }
        }

        // LLVOAvatar::getRenderPosition (root avatar)
        private static LLVector3 getRenderPosition(MotionAvatar avatar, MotionObject obj)
        {
            LLVector3 pos = obj.DrawablePosition;
            if (avatar.Data.PelvisFixup != 0f)
            {
                pos.Z += avatar.Data.PelvisFixup;
            }
            return pos;
        }

        // LLVOAvatar::updateRootPositionAndRotation
        private void updateRootPositionAndRotation(MotionAvatar avatar, MotionObject obj, float speed,
                                                   bool was_sit_ground_constrained, double frame_time, bool self)
        {
            CfAvatarRootData d = avatar.Data;
            if (!d.Is(AvatarRootFlags.OnObject))
            {
                if (avatar.TimeLast == 0.0)
                {
                    avatar.TimeLast = frame_time;
                    // CF-DEVIATION: Firestorm seeds mRoot from the object on the avatar's first frame; the library
                    // already did, so this continues from the library's mRoot instead.
                    avatar.RootPosition = targetAgent(obj);
                    avatar.RootRotation = d.RootRotation;
                }

                float delta_time = (float)(frame_time - avatar.TimeLast);
                delta_time = LLMathConst.llclamp(delta_time, DELTA_TIME_MIN, DELTA_TIME_MAX);
                avatar.TimeLast = frame_time;

                avatar.SpeedAccum = (avatar.SpeedAccum * 0.95f) + (speed * 0.05f);

                LLVector3d root_pos = World.getPosGlobalFromAgent(getRenderPosition(avatar, obj));
                root_pos.Z += d.HoverWeight;

                // mInAir (the ground test under the pelvis includes objects): the library's

                root_pos.Z -= (0.5f * d.BodySizeZ) - d.PelvisToFoot;
                if (!d.Is(AvatarRootFlags.Sitting) && !was_sit_ground_constrained)
                {
                    root_pos = root_pos + new LLVector3d(d.HoverOffset);
                    root_pos.Z += d.JellyOffsetZ;
                }

                avatar.RootPosition = World.getPosAgentFromGlobal(root_pos);
                avatar.RootValid = true;

                if (!d.Is(AvatarRootFlags.NoRotate))
                {
                    updateOrientation(avatar, obj, speed, delta_time, self);
                }
            }
            else
            {
                // Sitting on an object - mRoot is slaved to mDrawable orientation.
                LLVector3 pos = obj.Position;                       // the avatar's drawable, parent-relative
                pos = pos + d.HoverOffset * obj.Rotation;
                LLQuaternion rot = obj.Rotation;

                // the sat-on prim: relative to its linkset root's drawable
                if (!tryGetSeatFrame(d, out LLVector3 seat_pos, out LLQuaternion seat_rot))
                {
                    avatar.RootValid = false;       // the seat's motion is not known here yet: the library draws it
                    return;
                }
                avatar.RootPosition = seat_pos + pos * seat_rot;
                avatar.RootRotation = rot * seat_rot;
                avatar.RootValid = true;
                avatar.TimeLast = 0.0;
            }
        }

        // LLVOAvatar::updateOrientation
        private void updateOrientation(MotionAvatar avatar, MotionObject obj, float speed, float delta_time, bool self)
        {
            CfAvatarRootData d = avatar.Data;
            if (self && SelfFacingOverride)
            {
                d.AgentAt = SelfAgentAt;
                d.AgentUp = SelfAgentUp;
                d.CameraAt = SelfCameraAt;
            }
            var upDir = new LLVector3(0.0f, 0.0f, 1.0f);
            bool mouselook = self && d.Is(AvatarRootFlags.Mouselook);

            LLVector3 primDir;
            if (self)
            {
                primDir = d.AgentAt - LLVector3.projected_vec(d.AgentAt, d.AgentUp);
                primDir.normalize();
            }
            else
            {
                primDir = obj.Rotation.getMatrix3().getFwdRow();
            }
            LLVector3 velDir = obj.Velocity;
            velDir.normalize();
            if (World.DisableTurningAroundWhenWalkingBackwards && d.Is(AvatarRootFlags.Walk))
            {
                float vpD = LLVector3.Dot(velDir, primDir);
                if (vpD < -0.5f)
                {
                    velDir = velDir * -1.0f;
                }
            }
            LLVector3 fwdDir = LLVector3.lerp(primDir, velDir, LLMathConst.clamp_rescale(speed, 0.5f, 2.0f, 0.0f, 1.0f));
            if (mouselook)
            {
                if (d.Is(AvatarRootFlags.Flying))
                {
                    fwdDir = d.CameraAt;
                }
                else
                {
                    LLVector3 at_axis = d.CameraAt;
                    LLVector3 up_vector = d.AgentUp;
                    at_axis = at_axis - up_vector * LLVector3.Dot(at_axis, up_vector);
                    at_axis.normalize();

                    float dot = LLVector3.Dot(fwdDir, at_axis);
                    if (dot < 0f)
                    {
                        fwdDir = fwdDir - 2f * at_axis * dot;
                        fwdDir.normalize();
                    }
                }
            }

            LLQuaternion root_rotation = avatar.RootRotation;
            root_rotation.getEulerAngles(out float root_roll, out float root_pitch, out float _);

            LLVector3 pelvisDir = avatar.RootRotation.getMatrix3().getFwdRow();

            float pelvis_rot_threshold = LLMathConst.clamp_rescale(speed, 0.1f, 1.0f, World.AvatarRotateThresholdSlow, World.AvatarRotateThresholdFast);
            if (mouselook)
            {
                pelvis_rot_threshold *= MOUSELOOK_PELVIS_FOLLOW_FACTOR;
            }
            pelvis_rot_threshold *= LLMathConst.DEG_TO_RAD;

            float angle = LLVector3.angle_between(pelvisDir, fwdDir);

            if (root_roll < 1f * LLMathConst.DEG_TO_RAD && root_pitch < 5f * LLMathConst.DEG_TO_RAD)
            {
                if (!avatar.Turning && angle > pelvis_rot_threshold * 0.75f)
                {
                    avatar.Turning = true;
                }

                if (avatar.Turning)
                {
                    pelvis_rot_threshold *= 0.4f;
                    const float default_frame_sec = 0.016f;
                    float prev_frame_sec = _frameDelta;
                    if (default_frame_sec > prev_frame_sec)
                    {
                        pelvis_rot_threshold *= prev_frame_sec / default_frame_sec;
                    }
                }

                if (angle < pelvis_rot_threshold)
                {
                    avatar.Turning = false;
                }

                LLVector3 correction_vector = (pelvisDir - fwdDir)
                    * LLMathConst.clamp_rescale(angle, pelvis_rot_threshold * 0.75f, pelvis_rot_threshold, 1.0f, 0.0f);
                fwdDir = fwdDir + correction_vector;
            }
            else
            {
                avatar.Turning = false;
            }

            LLVector3 leftDir = LLVector3.Cross(upDir, fwdDir);
            leftDir.normalize();
            fwdDir = LLVector3.Cross(leftDir, upDir);
            LLQuaternion wQv = LLQuaternion.FromAxes(fwdDir, leftDir, upDir);

            // (self while turning: the library sets AGENT_CONTROL_TURN_LEFT/RIGHT in its own updateOrientation)

            float pelvis_lag_time;
            if (mouselook)
            {
                pelvis_lag_time = PELVIS_LAG_MOUSELOOK;
            }
            else if (d.Is(AvatarRootFlags.InAir))
            {
                pelvis_lag_time = PELVIS_LAG_FLYING;
                pelvis_lag_time *= LLMathConst.clamp_rescale(avatar.SpeedAccum, 0f, 15f, 3f, 1f);
            }
            else
            {
                const float turn_rate_delta = 0.0019f;
                pelvis_lag_time = MathF.Max(PELVIS_LAG_WALKING - (LLMathConst.llclamp(World.AvatarTurnSpeed, 0f, 100f) * turn_rate_delta),
                                            LLMathConst.F_ALMOST_ZERO);
            }

            float u = LLMathConst.llclamp(delta_time / pelvis_lag_time, 0.0f, 1.0f);
            avatar.RootRotation = LLQuaternion.slerp(u, avatar.RootRotation, wQv);
        }
    }
}
