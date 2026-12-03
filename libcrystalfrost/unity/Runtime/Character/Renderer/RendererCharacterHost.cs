// Part of libcrystalfrost (LGPL 2.1). The character port's host when the renderer runs Firestorm's motion controller

using System;
using System.Runtime.CompilerServices;
using CrystalFrost.Runtime.Motion;

namespace CrystalFrost.Runtime.Character.Renderer
{
    public sealed class RendererCharacterHost : ICharacterHost
    {
        public const int AVATAR_HOVER = 11001;

        private readonly RendererAnimationSession mSession;
        private readonly LLUUID mID;

        public ulong AvatarId { get; }

        public LLCharacter Character { get; }

        public bool HasState { get; internal set; }
        public uint StateFlags { get; internal set; } = CfCharacterStateFlags.Visible;
        public int UpdatePeriod { get; internal set; } = 1;
        public LLVector3d LookAtGlobal { get; internal set; }
        public LLVector3d PointAtGlobal { get; internal set; }
        public float PixelArea { get; internal set; } = 100000f;
        public float TimeFactor { get; internal set; } = 1f;
        public LLVector3 GroundNormal { get; internal set; } = LLVector3.z_axis;
        public float GroundHeight { get; internal set; }
        public float PhysicsLODFactor { get; internal set; } = 1f;

        public LLAvatarVisualParams VisualParams { get; internal set; }

        public bool OwnsVisualParams => VisualParams != null && VisualParams.HasWeights;

        public bool HasSkeleton { get; internal set; }
        public uint SkeletonSerial { get; internal set; }
        public LLVector3 BodySize { get; internal set; }
        public float PelvisToFoot { get; internal set; }
        public float Hover { get; internal set; }

        public bool PosedThisFrame { get; internal set; }
        public uint PoseSerial { get; internal set; }
        internal double LastUpdateTime;

        internal readonly StrongBox<LLVector3> LookAtPoint = new StrongBox<LLVector3>();
        internal readonly StrongBox<LLVector3> PointAtPoint = new StrongBox<LLVector3>();
        internal bool LookAtSet;
        internal bool PointAtSet;
        internal LLAnimPauseRequest PauseRequest;

        internal RendererCharacterHost(RendererAnimationSession session, ulong avatar_id)
        {
            mSession = session;
            AvatarId = avatar_id;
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


        public LLUUID getID() => mID;


        public double getFrameTimeSeconds() => mSession.FrameTime;
        public int getFrameCount() => mSession.FrameCount;
        public LLSmoothInterpolation getSmoothInterpolation() => mSession.Smooth;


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

        public LLQuaternion getCharacterRotation()
        {
            if (tryGetObject(out MotionObject obj))
            {
                return obj.Rotation;
            }
            LLJoint root = Character.getRootJoint();
            return root != null ? root.getRotation() : LLQuaternion.DEFAULT;
        }

        public LLVector3 getCharacterVelocity() => tryGetObject(out MotionObject obj) ? obj.Velocity : LLVector3.zero;

        public LLVector3 getCharacterAngularVelocity() => tryGetObject(out MotionObject obj) ? obj.AngularVelocity : LLVector3.zero;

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

            float segment_length = 2.0f;

            LLVector3d land_intersection = point_a;
            land_intersection.Z = world.resolveLandHeightGlobal(point_a);
            float normalized_land_distance = (float)(point_a.Z - land_intersection.Z) / segment_length;
            intersection = land_intersection;
            outNorm = landNormal(world, land_intersection);

            if (HasState && Is(CfCharacterStateFlags.FootPlane))
            {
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

        public float getPixelArea() => PixelArea;

        public LLVector3d getPosGlobalFromAgent(LLVector3 position) =>
            Motion != null ? Motion.World.getPosGlobalFromAgent(position) : new LLVector3d(position);

        public LLVector3 getPosAgentFromGlobal(LLVector3d position) =>
            Motion != null ? Motion.World.getPosAgentFromGlobal(position) : new LLVector3(position);

        public float getPreferredPelvisHeight() => 0f;

        public void requestStopMotion(LLMotion motion)
        {
        }

        public LLUUID remapMotionID(LLUUID id) => id;

        public void requestAnimationAsset(LLUUID asset_id) => mSession.requestAsset(asset_id);


        private LLVisualParam findParam(string param_name, bool warn)
        {
            LLVisualParam param = VisualParams?.getVisualParam(param_name);
            if (param == null && warn && VisualParams != null)
            {
                LLCharacterLog.warn("LLCharacter::setVisualParamWeight() Invalid visual parameter: " + param_name);
            }
            return param;
        }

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

        public float getVisualParamWeight(string param_name)
        {
            LLVisualParam param = VisualParams?.getVisualParam(param_name);
            return param != null ? param.getWeight() : 0f;
        }

        public float getVisualParamWeight(int index)
        {
            LLVisualParam param = VisualParams?.getVisualParam(index);
            if (param != null)
            {
                return param.getWeight();
            }
            return index == AVATAR_HOVER ? Hover : 0f;
        }

        public void updateVisualParams()
        {
            VisualParams?.updateVisualParams();
        }

        public ILLVisualParamInfo getVisualParam(string param_name) => VisualParams?.getVisualParam(param_name)?.getInfo();

        public bool hasUpperBodyMesh() => true;

        public bool isSelf() => IsSelf;

        public bool getAvatarPhysics() => Is(CfCharacterStateFlags.AvatarPhysics);

        public float getPhysicsLODFactor() => PhysicsLODFactor;
    }
}
