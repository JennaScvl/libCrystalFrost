// Part of libcrystalfrost (LGPL 2.1). The character port's host when the renderer runs Firestorm's motion controller
// (cf_set_animation_control(1)): one per avatar, answering every ICharacterHost read the way LLVOAvatar does, from what
// the library sends (CF_EVENT_CHARACTER_STATE / _SKELETON) and, for what moves every frame, from the render-clock motion
// (MotionSimulation) the renderer already runs. Library-side effects are no-ops (the library runs its own controller
// and does its own side) or go back through the session (the asset fetch).
//
// CF-DEVIATION summary (see each member):
// - getID() is a stand-in id made from the library's avatar key, not the agent UUID (only the asset callbacks and
//   logging read it).
// - getCharacterVelocity() does not subtract mStepObjectVelocity (the library's; not mirrored).
// - getGround() is LLWorld::resolveStepHeightGlobal with land from the render-clock land heights (normal by central
//   differences instead of the surface patch normals) and the server's foot plane as the library has it
//   (cf_character_state.ground_*: mFootPlane), in the region that holds the skeleton root (for avatarp->getRegion()).
// - Visual parameters (libcrystalfrost.h "Renderer visual parameters"): the CF_EVENT_VISUAL_PARAMS table's parameters
//   live here (LLAvatarVisualParams: Firestorm's LLVisualParam / LLDriverParam / LLPolyMorphTarget /
//   LLPolySkeletalDistortion weight logic), set from CF_EVENT_VISUAL_PARAM_WEIGHTS; the procedural motions write them
//   and updateVisualParams produces the blend shape weights and owned joint values the renderer draws. Parameters
//   outside the table are not here (reads return 0, writes fail, as LLCharacter's for an unknown parameter), except
//   AVATAR_HOVER's weight (the skeleton record's).

using System;
using System.Runtime.CompilerServices;
using CrystalFrost.Runtime.Motion;

namespace CrystalFrost.Runtime.Character.Renderer
{
    public sealed class RendererCharacterHost : ICharacterHost
    {
        /// <summary>llavatarappearancedefines.h AVATAR_HOVER (the hover visual parameter's id).</summary>
        public const int AVATAR_HOVER = 11001;

        private readonly RendererAnimationSession mSession;
        private readonly LLUUID mID;

        /// <summary>cf_avatar.avatar_id (the key every library record names the avatar by).</summary>
        public ulong AvatarId { get; }

        /// <summary>The character (skeleton + motion controller) this host answers for.</summary>
        public LLCharacter Character { get; }

        // ---- CF_EVENT_CHARACTER_STATE ---------------------------------------------------------------------------------
        public bool HasState { get; internal set; }
        public uint StateFlags { get; internal set; } = CfCharacterStateFlags.Visible;
        public int UpdatePeriod { get; internal set; } = 1;
        public LLVector3d LookAtGlobal { get; internal set; }
        public LLVector3d PointAtGlobal { get; internal set; }
        /// <summary>getPixelArea(): until the library says, as a UI avatar's (100000: no motion LOD fade).</summary>
        public float PixelArea { get; internal set; } = 100000f;
        public float TimeFactor { get; internal set; } = 1f;
        /// <summary>LLVOAvatar::mFootPlane xyz (cf_character_state ground_normal); valid with CfCharacterStateFlags.FootPlane.</summary>
        public LLVector3 GroundNormal { get; internal set; } = LLVector3.z_axis;
        /// <summary>LLVOAvatar::mFootPlane w (cf_character_state ground_height): the plane constant, region frame.</summary>
        public float GroundHeight { get; internal set; }
        /// <summary>LLVOAvatar::sPhysicsLODFactor as the library has it (1, Firestorm's default, until the state says).</summary>
        public float PhysicsLODFactor { get; internal set; } = 1f;

        // ---- CF_EVENT_VISUAL_PARAMS / _WEIGHTS -------------------------------------------------------------------------
        /// <summary>
        /// The table's parameters on this avatar (null until the table arrived). Their outputs are the renderer's once
        /// <see cref="LLAvatarVisualParams.HasWeights"/> (the library stopped sending them for the avatar).
        /// </summary>
        public LLAvatarVisualParams VisualParams { get; internal set; }

        /// <summary>The renderer draws this avatar's table blend shapes and owned joints from <see cref="VisualParams"/>.</summary>
        public bool OwnsVisualParams => VisualParams != null && VisualParams.HasWeights;

        // ---- CF_EVENT_CHARACTER_SKELETON -------------------------------------------------------------------------------
        /// <summary>The library's joint positions and scales have arrived (until then: avatar_skeleton.xml's rest pose).</summary>
        public bool HasSkeleton { get; internal set; }
        public uint SkeletonSerial { get; internal set; }
        public LLVector3 BodySize { get; internal set; }
        public float PelvisToFoot { get; internal set; }
        public float Hover { get; internal set; }

        // ---- per frame (RendererAnimationSession.Step) -----------------------------------------------------------------
        /// <summary>The pose was updated (a normal update: joints moved) in the latest Step.</summary>
        public bool PosedThisFrame { get; internal set; }
        /// <summary>Rises with every normal update.</summary>
        public uint PoseSerial { get; internal set; }
        /// <summary>computeNeedsUpdate's mLastImpostorUpdateFrameTime stand-in: the frame time of the last full update.</summary>
        internal double LastUpdateTime;

        // animation data the motions read through pointers in Firestorm (LLHUDEffectLookAt / PointAt's mTargetPos)
        internal readonly StrongBox<LLVector3> LookAtPoint = new StrongBox<LLVector3>();
        internal readonly StrongBox<LLVector3> PointAtPoint = new StrongBox<LLVector3>();
        internal bool LookAtSet;
        internal bool PointAtSet;
        internal LLAnimPauseRequest PauseRequest;

        internal RendererCharacterHost(RendererAnimationSession session, ulong avatar_id)
        {
            mSession = session;
            AvatarId = avatar_id;
            // "CFRENDER" + the key: unique among this session's characters (LLKeyframeMotion::onLoadComplete finds its
            // character by id).
            mID = new LLUUID(0x4346_5245_4E44_4552UL, avatar_id);
            Character = new LLCharacter(this);
        }

        public bool Is(uint flag) => (StateFlags & flag) != 0;
        public bool IsSelf => Is(CfCharacterStateFlags.Self);

        private MotionSimulation Motion => mSession.Motion;

        private bool tryGetObject(out MotionObject obj)
        {
            obj = null;
            return Motion != null && Motion.TryGetObject(AvatarId, out obj);
        }

        // ---- identity -------------------------------------------------------------------------------------------------

        /// <summary>CF-DEVIATION: a stand-in id from the library's avatar key (see the file header).</summary>
        public LLUUID getID() => mID;

        // ---- frame clock ----------------------------------------------------------------------------------------------

        public double getFrameTimeSeconds() => mSession.FrameTime;
        public int getFrameCount() => mSession.FrameCount;
        public LLSmoothInterpolation getSmoothInterpolation() => mSession.Smooth;

        // ---- LLVOAvatar ---------------------------------------------------------------------------------------------

        /// <summary>
        /// getCharacterPosition(): mDrawable->getPositionAgent(): the drawable's agent position (a seated avatar's through
        /// its seat). Until the render-clock motion knows the avatar: the skeleton root.
        /// </summary>
        public LLVector3 getCharacterPosition()
        {
            if (tryGetObject(out MotionObject obj))
            {
                if (!obj.Is(MotionFlags.Child))
                {
                    return obj.DrawablePosition;
                }
                if (Motion.TryGetAvatarRender(AvatarId, out LLVector3 render_pos, out _))
                {
                    return render_pos;
                }
            }
            LLJoint root = Character.getRootJoint();
            return root != null ? root.getPosition() : LLVector3.zero;
        }

        /// <summary>getCharacterRotation(): getRotation() (the object's own rotation; parent-relative when seated).</summary>
        public LLQuaternion getCharacterRotation()
        {
            if (tryGetObject(out MotionObject obj))
            {
                return obj.Rotation;
            }
            LLJoint root = Character.getRootJoint();
            return root != null ? root.getRotation() : LLQuaternion.DEFAULT;
        }

        /// <summary>getCharacterVelocity(): getVelocity() - mStepObjectVelocity. CF-DEVIATION: without mStepObjectVelocity.</summary>
        public LLVector3 getCharacterVelocity() => tryGetObject(out MotionObject obj) ? obj.Velocity : LLVector3.zero;

        /// <summary>getCharacterAngularVelocity(): getAngularVelocity().</summary>
        public LLVector3 getCharacterAngularVelocity() => tryGetObject(out MotionObject obj) ? obj.AngularVelocity : LLVector3.zero;

        /// <summary>
        /// getGround(in_pos_agent, out_pos_agent, outNorm): LLWorld::resolveStepHeightGlobal(this, in_pos + Z,
        /// in_pos - Z): the land under the point, or the avatar's foot plane (the server's mFootPlane) when it is hit
        /// first. The land normal is a central difference of the land heights.
        /// </summary>
        public void getGround(LLVector3 inPos, out LLVector3 outPos, out LLVector3 outNorm)
        {
            LLVector3d z_vec = new LLVector3d(0.0, 0.0, 1.0);
            LLVector3d in_global = getPosGlobalFromAgent(inPos);
            LLVector3d point_a = new LLVector3d(in_global.X + z_vec.X, in_global.Y + z_vec.Y, in_global.Z + z_vec.Z);
            LLVector3d point_b = new LLVector3d(in_global.X - z_vec.X, in_global.Y - z_vec.Y, in_global.Z - z_vec.Z);

            MotionWorld world = Motion?.World;
            LLVector3d intersection;
            if (world == null || world.getRegionFromPosGlobal(point_a) == null)
            {
                // We're outside the world
                intersection = new LLVector3d(0.5 * (point_a.X + point_b.X), 0.5 * (point_a.Y + point_b.Y), 0.5 * (point_a.Z + point_b.Z));
                outNorm = LLVector3.z_axis;
                outPos = getPosAgentFromGlobal(intersection);
                return;
            }

            float segment_length = 2.0f; // |point_a - point_b|

            // get land height (the line is parallel to the z axis)
            LLVector3d land_intersection = point_a;
            land_intersection.Z = world.resolveLandHeightGlobal(point_a);
            float normalized_land_distance = (float)(point_a.Z - land_intersection.Z) / segment_length;
            intersection = land_intersection;
            outNorm = landNormal(world, land_intersection);

            if (HasState && Is(CfCharacterStateFlags.FootPlane))
            {
                // avatarp->mFootPlane, region frame of avatarp->getRegion(): the region holding the skeleton root
                LLVector3 foot_plane_normal = GroundNormal;
                LLJoint root = Character.getRootJoint();
                LLVector3d root_global = root != null ? getPosGlobalFromAgent(root.getWorldPosition()) : in_global;
                MotionRegion avatar_region = world.getRegionFromPosGlobal(root_global) ?? world.getRegionFromPosGlobal(point_a);
                LLVector3 start_pt = avatar_region.getPosRegionFromGlobal(point_a);
                // added 0.05 meters to compensate for error in foot plane reported by Havok
                float norm_dist_from_plane = (dot(start_pt, foot_plane_normal) - GroundHeight) + 0.05f;
                norm_dist_from_plane = LLMathConst.llclamp(norm_dist_from_plane / segment_length, 0f, 1f);
                if (norm_dist_from_plane < normalized_land_distance)
                {
                    // collided with object before land
                    intersection = point_a;
                    intersection.Z -= norm_dist_from_plane * segment_length;
                    outNorm = foot_plane_normal;
                }
            }

            outPos = getPosAgentFromGlobal(intersection);
        }

        private static float dot(LLVector3 a, LLVector3 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;

        private static LLVector3 landNormal(MotionWorld world, LLVector3d p)
        {
            const double h = 0.5;
            float hx0 = world.resolveLandHeightGlobal(new LLVector3d(p.X - h, p.Y, p.Z));
            float hx1 = world.resolveLandHeightGlobal(new LLVector3d(p.X + h, p.Y, p.Z));
            float hy0 = world.resolveLandHeightGlobal(new LLVector3d(p.X, p.Y - h, p.Z));
            float hy1 = world.resolveLandHeightGlobal(new LLVector3d(p.X, p.Y + h, p.Z));
            var n = new LLVector3(-(hx1 - hx0) / (float)(2 * h), -(hy1 - hy0) / (float)(2 * h), 1f);
            n.normalize();
            return n;
        }

        /// <summary>getTimeDilation(): mRegionp->getTimeDilation(), 1 without a region.</summary>
        public float getTimeDilation()
        {
            if (tryGetObject(out MotionObject obj))
            {
                MotionRegion region = Motion.World.GetRegion(obj.RegionHandle);
                if (region != null)
                {
                    return region.TimeDilation;
                }
            }
            return 1f;
        }

        /// <summary>getPixelArea(): mPixelArea, as the library has it.</summary>
        public float getPixelArea() => PixelArea;

        public LLVector3d getPosGlobalFromAgent(LLVector3 position) =>
            Motion != null ? Motion.World.getPosGlobalFromAgent(position) : new LLVector3d(position);

        public LLVector3 getPosAgentFromGlobal(LLVector3d position) =>
            Motion != null ? Motion.World.getPosAgentFromGlobal(position) : new LLVector3(position);

        /// <summary>LLCharacter::getPreferredPelvisHeight(): mPreferredPelvisHeight, which Firestorm never sets (0).</summary>
        public float getPreferredPelvisHeight() => 0f;

        /// <summary>
        /// requestStopMotion(motion): nothing here. The library's own controller runs the same motion and makes the
        /// self avatar's gAgent.requestStopMotion itself.
        /// </summary>
        public void requestStopMotion(LLMotion motion)
        {
        }

        /// <summary>
        /// remapMotionID(id): the identity. CF-MOVED(LIBRARY): the library remaps before it sends a command; motions this
        /// controller starts itself (emotes named by keyframe assets) are never remapped by Firestorm's table either.
        /// </summary>
        public LLUUID remapMotionID(LLUUID id) => id;

        /// <summary>gAssetStorage->getAssetData: cf_request_animation_asset through the session (once per wait).</summary>
        public void requestAnimationAsset(LLUUID asset_id) => mSession.requestAsset(asset_id);

        // ---- visual parameters (LLCharacter's visual param map, LLVOAvatar::updateVisualParams) -----------------------

        private LLVisualParam findParam(string param_name, bool warn)
        {
            LLVisualParam param = VisualParams?.getVisualParam(param_name);
            if (param == null && warn && VisualParams != null)
            {
                LLCharacterLog.warn("LLCharacter::setVisualParamWeight() Invalid visual parameter: " + param_name);
            }
            return param;
        }

        /// <summary>
        /// LLCharacter::setVisualParamWeight(param_name, weight, upload_bake): the parameter's setWeight. CF-CUT(LIBRARY):
        /// LLVOAvatarSelf::setParamWeight's writes to the agent's wearables (cross-wearable parameters).
        /// </summary>
        public bool setVisualParamWeight(string param_name, float weight, bool upload_bake)
        {
            LLVisualParam param = findParam(param_name, true);
            if (param == null)
            {
                return false;
            }
            param.setWeight(weight, upload_bake);
            return true;
        }

        /// <summary>LLCharacter::setVisualParamWeight(S32 index, weight, upload_bake): by id (mVisualParamIndexMap).</summary>
        public bool setVisualParamWeight(int index, float weight, bool upload_bake)
        {
            LLVisualParam param = VisualParams?.getVisualParam(index);
            if (param == null)
            {
                if (VisualParams != null)
                {
                    LLCharacterLog.warn("LLCharacter::setVisualParamWeight() Invalid visual parameter index: " + index);
                }
                return false;
            }
            param.setWeight(weight, upload_bake);
            return true;
        }

        /// <summary>LLCharacter::getVisualParamWeight(param_name): getWeight(), 0 if there is no such parameter.</summary>
        public float getVisualParamWeight(string param_name)
        {
            LLVisualParam param = VisualParams?.getVisualParam(param_name);
            return param != null ? param.getWeight() : 0f;
        }

        /// <summary>
        /// LLCharacter::getVisualParamWeight(S32 index): by id; 0 if there is no such parameter, except AVATAR_HOVER
        /// (not a table parameter): the skeleton record's weight.
        /// </summary>
        public float getVisualParamWeight(int index)
        {
            LLVisualParam param = VisualParams?.getVisualParam(index);
            if (param != null)
            {
                return param.getWeight();
            }
            return index == AVATAR_HOVER ? Hover : 0f;
        }

        /// <summary>LLVOAvatar::updateVisualParams() (see LLAvatarVisualParams.updateVisualParams).</summary>
        public void updateVisualParams()
        {
            VisualParams?.updateVisualParams();
        }

        /// <summary>
        /// getVisualParam(name): the table parameter's description (the name compared case-insensitively), null if the
        /// table has none of that name (or has not arrived: LLEmote then drives no morph, LLPhysicsMotion fails to
        /// initialize, as Firestorm's do for a missing parameter).
        /// </summary>
        public ILLVisualParamInfo getVisualParam(string param_name) => VisualParams?.getVisualParam(param_name)?.getInfo();

        /// <summary>getUpperBodyMesh() != NULL: every avatar here has the system body.</summary>
        public bool hasUpperBodyMesh() => true;

        /// <summary>isSelf(): cf_character_state's CF_CHARACTER_SELF.</summary>
        public bool isSelf() => IsSelf;

        /// <summary>"AvatarPhysics": cf_character_state's CF_CHARACTER_AVATAR_PHYSICS (the library's setting).</summary>
        public bool getAvatarPhysics() => Is(CfCharacterStateFlags.AvatarPhysics);

        /// <summary>sPhysicsLODFactor: cf_character_state.physics_lod_factor.</summary>
        public float getPhysicsLODFactor() => PhysicsLODFactor;
    }
}
