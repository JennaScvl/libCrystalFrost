// Part of libcrystalfrost (LGPL 2.1). The world state Firestorm's per-frame motion reads: regions (LLViewerRegion's
// handle, width, time dilation, circuit), the agent frame's origin, terrain heights, and the settings
// LLViewerObjectList::update() applies. Translated from llworld.cpp / llviewerregion.cpp (and libcrystalfrost's land
// height lookup, Session::Impl::landHeight).

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Motion
{
    public sealed class MotionRegion
    {
        public ulong Handle;
        public double OriginX;      // global metres
        public double OriginY;
        public float Width = 256f;
        public float TimeDilation = 1f;
        public bool CircuitStale;
        public float[] Heights;     // (width + 1)^2, x + y * pitch
        public int Pitch;

        public LLVector3d getPosGlobalFromRegion(LLVector3 pos) => new LLVector3d(OriginX + pos.X, OriginY + pos.Y, pos.Z);

        public LLVector3 getPosRegionFromGlobal(LLVector3d pos) =>
            new LLVector3((float)(pos.X - OriginX), (float)(pos.Y - OriginY), (float)pos.Z);

        /// <summary>LLViewerRegion::pointInRegionGlobal.</summary>
        public bool pointInRegionGlobal(LLVector3d point_global)
        {
            LLVector3 pos_region = getPosRegionFromGlobal(point_global);
            if (pos_region.X < 0)
            {
                return false;
            }
            if (pos_region.X >= Width)
            {
                return false;
            }
            if (pos_region.Y < 0)
            {
                return false;
            }
            if (pos_region.Y >= Width)
            {
                return false;
            }
            return true;
        }
    }

    public sealed class MotionWorld
    {
        private readonly Dictionary<ulong, MotionRegion> _regions = new();
        private readonly List<MotionRegion> _regionList = new();

        public ulong AgentRegionHandle { get; private set; }
        public double AgentOriginX { get; private set; }
        public double AgentOriginY { get; private set; }
        public float RegionMaxHeight { get; private set; } = 4096f;

        // LLViewerObject statics, as LLViewerObjectList::update() sets them
        public bool VelocityInterpolate { get; private set; } = true;
        public double PhaseOutUpdateInterpolationTime { get; private set; } = 3.0;   // sPhaseOutUpdateInterpolationTime
        public double MaxUpdateInterpolationTime { get; private set; } = 1.0;        // sMaxUpdateInterpolationTime
        public double MaxRegionCrossingInterpolationTime { get; private set; } = 1.0;
        public int RegionCrossingMovementFix { get; private set; }
        public bool NoFlyHeightLimit { get; private set; }
        public bool DisableTurningAroundWhenWalkingBackwards { get; private set; }
        public float AvatarRotateThresholdSlow { get; private set; } = 60f;
        public float AvatarRotateThresholdFast { get; private set; } = 2f;
        public float AvatarTurnSpeed { get; private set; }

        public static void OriginFromHandle(ulong handle, out double x, out double y)
        {
            x = (double)(uint)(handle >> 32);
            y = (double)(uint)(handle & 0xFFFFFFFFul);
        }

        /// <summary>CF_EVENT_MOTION_REGIONS.</summary>
        public unsafe void ApplyRegions(CfMotionRegions* header, CfMotionRegion* regions)
        {
            AgentRegionHandle = header->AgentRegion;
            OriginFromHandle(AgentRegionHandle, out double ax, out double ay);
            AgentOriginX = ax;
            AgentOriginY = ay;
            RegionMaxHeight = header->MaxHeight;
            VelocityInterpolate = (header->Settings & MotionSettings.VelocityInterpolate) != 0;
            NoFlyHeightLimit = (header->Settings & MotionSettings.NoFlyHeightLimit) != 0;
            DisableTurningAroundWhenWalkingBackwards = (header->Settings & MotionSettings.NoTurnBackwards) != 0;
            PhaseOutUpdateInterpolationTime = header->PhaseOutStart;
            MaxUpdateInterpolationTime = header->PhaseOutEnd;
            MaxRegionCrossingInterpolationTime = header->RegionCrossingTime;
            RegionCrossingMovementFix = header->RegionCrossingFix;
            AvatarRotateThresholdSlow = header->RotateThresholdSlow;
            AvatarRotateThresholdFast = header->RotateThresholdFast;
            AvatarTurnSpeed = header->TurnSpeed;

            var present = new HashSet<ulong>();
            for (int i = 0; i < header->Count; ++i)
            {
                CfMotionRegion* r = regions + i;
                present.Add(r->Handle);
                if (!_regions.TryGetValue(r->Handle, out MotionRegion region))
                {
                    region = new MotionRegion { Handle = r->Handle };
                    OriginFromHandle(r->Handle, out region.OriginX, out region.OriginY);
                    _regions[r->Handle] = region;
                }
                region.Width = r->Width;
                region.TimeDilation = r->TimeDilation;
                region.CircuitStale = r->CircuitStale != 0;
            }
            var gone = new List<ulong>();
            foreach (ulong handle in _regions.Keys)
            {
                if (!present.Contains(handle))
                {
                    gone.Add(handle);
                }
            }
            foreach (ulong handle in gone)
            {
                _regions.Remove(handle);
            }
            _regionList.Clear();
            _regionList.AddRange(_regions.Values);
        }

        /// <summary>CF_EVENT_LAND_HEIGHTS.</summary>
        public unsafe void ApplyLandHeights(CfLandHeights* header, float* heights)
        {
            if (!_regions.TryGetValue(header->Handle, out MotionRegion region))
            {
                region = new MotionRegion { Handle = header->Handle, Width = header->Width };
                OriginFromHandle(header->Handle, out region.OriginX, out region.OriginY);
                _regions[header->Handle] = region;
                _regionList.Add(region);
            }
            int count = header->Pitch * header->Pitch;
            if (region.Heights == null || region.Heights.Length != count)
            {
                region.Heights = new float[count];
            }
            for (int i = 0; i < count; ++i)
            {
                region.Heights[i] = heights[i];
            }
            region.Pitch = header->Pitch;
        }

        public MotionRegion GetRegion(ulong handle) => _regions.TryGetValue(handle, out MotionRegion region) ? region : null;

        /// <summary>LLWorld::getRegionFromPosGlobal.</summary>
        public MotionRegion getRegionFromPosGlobal(LLVector3d pos)
        {
            foreach (MotionRegion region in _regionList)
            {
                if (region.pointInRegionGlobal(pos))
                {
                    return region;
                }
            }
            return null;
        }

        /// <summary>The agent frame: global minus the agent region's origin (LLViewerRegion::getPosAgentFromRegion).</summary>
        public LLVector3 getPosAgentFromGlobal(LLVector3d pos) =>
            new LLVector3((float)(pos.X - AgentOriginX), (float)(pos.Y - AgentOriginY), (float)pos.Z);

        public LLVector3d getPosGlobalFromAgent(LLVector3 pos) => new LLVector3d(pos.X + AgentOriginX, pos.Y + AgentOriginY, pos.Z);

        /// <summary>LLWorld::positionRegionValidGlobal.</summary>
        public bool positionRegionValidGlobal(LLVector3d pos_global)
        {
            foreach (MotionRegion region in _regionList)
            {
                if (region.pointInRegionGlobal(pos_global))
                {
                    return true;
                }
            }
            return false;
        }

        /// <summary>LLWorld::resolveLandHeightGlobal, through libcrystalfrost's land height lookup.</summary>
        public float resolveLandHeightGlobal(LLVector3d pos_global)
        {
            MotionRegion region = getRegionFromPosGlobal(pos_global);
            if (region != null)
            {
                LLVector3 pos_region = region.getPosRegionFromGlobal(pos_global);
                if (landHeight(region, pos_region.X, pos_region.Y, out float height))
                {
                    return height;
                }
                return 0.0f;
            }
            return 0.0f;
        }

        // libcrystalfrost Session::Impl::landHeight
        private static bool landHeight(MotionRegion region, float x, float y, out float height)
        {
            height = 0f;
            if (region.Heights == null || region.Heights.Length == 0)
            {
                return false;
            }
            int pitch = region.Pitch;
            float max = region.Width - 1.001f;
            x = LLMathConst.llclamp(x, 0f, max);
            y = LLMathConst.llclamp(y, 0f, max);
            int ix = (int)x;
            int iy = (int)y;
            float fx = x - ix;
            float fy = y - iy;
            float[] h = region.Heights;
            float h00 = h[ix + iy * pitch];
            float h10 = h[ix + 1 + iy * pitch];
            float h01 = h[ix + (iy + 1) * pitch];
            float h11 = h[ix + 1 + (iy + 1) * pitch];
            height = (h00 * (1f - fx) + h10 * fx) * (1f - fy) + (h01 * (1f - fx) + h11 * fx) * fy;
            return true;
        }

        /// <summary>LLWorld::getMinAllowedZ: objects may go up to their radius underground.</summary>
        public float getMinAllowedZ(LLVector3 scale, LLVector3d global_pos)
        {
            float land_height = resolveLandHeightGlobal(global_pos);
            float radius = 0.5f * scale.length();
            return land_height - radius;
        }

        /// <summary>LLWorld::clipToVisibleRegions.</summary>
        public LLVector3d clipToVisibleRegions(LLVector3d start_pos, LLVector3d end_pos)
        {
            if (positionRegionValidGlobal(end_pos))
            {
                return end_pos;
            }

            MotionRegion regionp = getRegionFromPosGlobal(start_pos);
            if (regionp == null)
            {
                return start_pos;
            }

            LLVector3d delta_pos = end_pos - start_pos;
            var delta_pos_abs = new LLVector3d(Math.Abs(delta_pos.X), Math.Abs(delta_pos.Y), Math.Abs(delta_pos.Z));

            LLVector3 region_coord = regionp.getPosRegionFromGlobal(end_pos);
            double clip_factor = 1.0;
            float region_width = regionp.Width;
            if (region_coord.X < 0f)
            {
                if (region_coord.Y < region_coord.X)
                {
                    clip_factor = -(region_coord.Y / delta_pos_abs.Y);
                }
                else
                {
                    clip_factor = -(region_coord.X / delta_pos_abs.X);
                }
            }
            else if (region_coord.X > region_width)
            {
                if (region_coord.Y > region_coord.X)
                {
                    clip_factor = (region_coord.Y - region_width) / delta_pos_abs.Y;
                }
                else
                {
                    clip_factor = (region_coord.X - region_width) / delta_pos_abs.X;
                }
            }
            else if (region_coord.Y < 0f)
            {
                clip_factor = -(region_coord.Y / delta_pos_abs.Y);
            }
            else if (region_coord.Y > region_width)
            {
                clip_factor = (region_coord.Y - region_width) / delta_pos_abs.Y;
            }

            // clamp to within region dimensions
            LLVector3d final_region_pos = new LLVector3d(region_coord) - (delta_pos * clip_factor);
            final_region_pos.X = LLMathConst.llclamp(final_region_pos.X, 0.0, (double)(region_width - LLMathConst.F_ALMOST_ZERO));
            final_region_pos.Y = LLMathConst.llclamp(final_region_pos.Y, 0.0, (double)(region_width - LLMathConst.F_ALMOST_ZERO));
            final_region_pos.Z = LLMathConst.llclamp(final_region_pos.Z, 0.0, (double)(RegionMaxHeight - LLMathConst.F_ALMOST_ZERO));
            return regionp.getPosGlobalFromRegion(new LLVector3((float)final_region_pos.X, (float)final_region_pos.Y, (float)final_region_pos.Z));
        }
    }
}
