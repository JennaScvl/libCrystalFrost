// libcrystalfrost - the build tools' manipulators, ported from newview/llmaniptranslate.cpp (see port/cf_manip_model.h).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
//
// LLManipTranslate with the selection's side (saving transforms, the per-object loop, the updates sent at the end)
// in the library (port/cf_manip_model.cpp): handleMouseDownOnPart sends "begin", handleHover sends "translate"
// with its clamped_relative_move, handleMouseUp sends "end".
using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Manip
{
    public sealed class LLManipTranslate : LLManip
    {
        private const int NUM_AXES = 3;
        private const int MOUSE_DRAG_SLOP = 2;       // pixels
        private const float SELECTED_ARROW_SCALE = 1.3f;
        private const float MANIPULATOR_HOTSPOT_START = 0.2f;
        private const float MANIPULATOR_HOTSPOT_END = 1.2f;
        private const float SNAP_GUIDE_SCREEN_SIZE = 0.7f;
        private const float MIN_PLANE_MANIP_DOT_PRODUCT = 0.25f;
        private const float PLANE_TICK_SIZE = 0.4f;
        private const float MANIPULATOR_SCALE_HALF_LIFE = 0.07f;
        private const float SNAP_ARROW_SCALE = 0.7f;

        private static readonly EManipPart[] MANIPULATOR_IDS =
        {
            EManipPart.LL_X_ARROW,
            EManipPart.LL_Y_ARROW,
            EManipPart.LL_Z_ARROW,
            EManipPart.LL_X_ARROW,
            EManipPart.LL_Y_ARROW,
            EManipPart.LL_Z_ARROW,
            EManipPart.LL_YZ_PLANE,
            EManipPart.LL_XZ_PLANE,
            EManipPart.LL_XY_PLANE,
        };

        private static readonly int[] ARROW_TO_AXIS = { VX, VX, VY, VZ };

        private struct ManipulatorHandle
        {
            public LLVector3 mStartPosition;
            public LLVector3 mEndPosition;
            public EManipPart mManipID;
            public float mHotSpotRadius;

            public ManipulatorHandle(LLVector3 start_pos, LLVector3 end_pos, EManipPart id, float radius)
            {
                mStartPosition = start_pos;
                mEndPosition = end_pos;
                mManipID = id;
                mHotSpotRadius = radius;
            }
        }

        private int mLastHoverMouseX = -1;
        private int mLastHoverMouseY = -1;
        private bool mMouseOutsideSlop;
        private bool mCopyMadeThisDrag;
        private bool mWarningNoDragCopy;   // <FS:Zi> Warning when trying to duplicate while in edit linked parts/select face mode
        private int mMouseDownX = -1;
        private int mMouseDownY = -1;
        private float mAxisArrowLength = 50f;
        private float mConeSize;
        private float mArrowLengthMeters;
        private float mGridSizeMeters = 1f;
        private float mPlaneManipOffsetMeters;
        private LLVector3 mManipNormal;
        private LLVector3d mDragCursorStartGlobal;
        private LLVector3d mDragSelectionStartGlobal;
        private float mSnapOffsetMeters;
        private LLVector3 mSnapOffsetAxis;
        private LLQuaternion mGridRotation = LLQuaternion.DEFAULT;
        private LLVector3 mGridOrigin;
        private LLVector3 mGridScale = new LLVector3(1f, 1f, 1f);
        private float mSubdivisions = 10f;
        private LLVector3 mArrowScales = new LLVector3(1f, 1f, 1f);
        private LLVector3 mPlaneScales = new LLVector3(1f, 1f, 1f);
        private LLVector4 mPlaneManipPositions = new LLVector4(1f, 1f, 1f, 1f);
        private readonly LLVector4[] mManipulatorVertices = new LLVector4[18];

        public LLManipTranslate(IManipHost host) : base(host)
        {
        }

        public override string ToolName => "translate";

        public override bool handleMouseDown(int x, int y, int mask)
        {
            bool handled = false;

            // didn't click in any UI object, so must have clicked in the world
            if (mHighlightedPart == EManipPart.LL_X_ARROW ||
                mHighlightedPart == EManipPart.LL_Y_ARROW ||
                mHighlightedPart == EManipPart.LL_Z_ARROW ||
                mHighlightedPart == EManipPart.LL_YZ_PLANE ||
                mHighlightedPart == EManipPart.LL_XZ_PLANE ||
                mHighlightedPart == EManipPart.LL_XY_PLANE)
            {
                handled = handleMouseDownOnPart(x, y, mask);
            }

            return handled;
        }

        // Assumes that one of the arrows on an object was hit.
        public override bool handleMouseDownOnPart(int x, int y, int mask)
        {
            bool can_move = canAffectSelection();
            if (!can_move)
            {
                return false;
            }

            highlightManipulators(x, y);
            EManipPart hit_part = mHighlightedPart;

            if ((hit_part != EManipPart.LL_X_ARROW) &&
                (hit_part != EManipPart.LL_Y_ARROW) &&
                (hit_part != EManipPart.LL_Z_ARROW) &&
                (hit_part != EManipPart.LL_YZ_PLANE) &&
                (hit_part != EManipPart.LL_XZ_PLANE) &&
                (hit_part != EManipPart.LL_XY_PLANE))
            {
                return true;
            }

            mHelpTextTimerStart = mHost.Now;
            sNumTimesHelpTextShown++;

            mGridOrigin = mObjectSelection.GridOrigin;
            mGridRotation = mObjectSelection.GridRotation;
            mGridScale = mObjectSelection.GridScale;

            // the library: enableSilhouette(false), saveSelectedObjectTransform(SELECT_ACTION_TYPE_MOVE)
            mHost.Send(ToolName, "begin", ("part", (int)hit_part));

            mManipPart = hit_part;
            mMouseDownX = x;
            mMouseDownY = y;
            mMouseOutsideSlop = false;

            if (!mObjectSelection.HasFirstMoveable)
            {
                // didn't find the object in our selection...oh well
                return true;
            }

            // Compute unit vectors for arrow hit and a plane through that vector
            bool axis_exists = getManipAxis(mManipPart, out LLVector3 axis);
            getManipNormal(mManipPart, out mManipNormal);

            // TomY: The above should (?) be identical to the below
            LLVector3 select_center_agent = getPivotPoint();
            mSubdivisions = getSubdivisionLevel(select_center_agent, axis_exists ? axis : LLVector3.z_axis, getMinGridScale());

            // if we clicked on a planar manipulator, recenter mouse cursor
            if (mManipPart >= EManipPart.LL_YZ_PLANE && mManipPart <= EManipPart.LL_XY_PLANE)
            {
                if (!mHost.ProjectPosAgentToScreen(select_center_agent, out int mouse_x, out int mouse_y))
                {
                    // mouse_pos may be nonsense
                }
                else if (mObjectSelection.GetBOOL("SnapToMouseCursor"))
                {
                    mHost.SetMousePositionScreen(mouse_x, mouse_y);
                    x = mouse_x;
                    y = mouse_y;
                }
            }

            LLVector3d object_start_global = new LLVector3d(getPivotPoint());
            getMousePointOnPlaneGlobal(out mDragCursorStartGlobal, x, y, object_start_global, mManipNormal);
            mDragSelectionStartGlobal = object_start_global;
            mCopyMadeThisDrag = false;

            // Route future Mouse messages here preemptively.  (Release on mouse up.)
            setMouseCapture(true);

            return true;
        }

        public override bool handleHover(int x, int y, int mask)
        {
            // Translation tool only works if mouse button is down.
            // Bail out if mouse not down.
            if (!hasMouseCapture())
            {
                highlightManipulators(x, y);
                return true;
            }

            if (mObjectSelection.IsEmpty)
            {
                // Somehow the object got deselected while we were dragging it (LLManip::handleHover).
                handleDeselect();
                return true;
            }

            // <FS:Zi> Warning when trying to duplicate while in edit linked parts/select face mode
            if (mask == MASK_COPY && !mObjectSelection.NoIndividual)
            {
                if (!mWarningNoDragCopy)
                {
                    mWarningNoDragCopy = true;
                    mHost.Send(ToolName, "invalid");
                }
                return true;
            }
            // </FS:Zi>

            // Handle auto-rotation if necessary.
            int world_width = mHost.WorldViewWidthScaled;
            float ROTATE_ANGLE_PER_SECOND = 30f * LLMathConst.DEG_TO_RAD;
            int ROTATE_H_MARGIN = world_width / 20;
            float rotate_angle = ROTATE_ANGLE_PER_SECOND / mHost.FPSClamped;
            bool rotated = false;

            // ...build mode moves camera about focus point
            if (mObjectSelection.SelectType != ESelectType.SELECT_TYPE_HUD)
            {
                if (x < ROTATE_H_MARGIN)
                {
                    mHost.CameraOrbitAround(rotate_angle);
                    rotated = true;
                }
                else if (x > world_width - ROTATE_H_MARGIN)
                {
                    mHost.CameraOrbitAround(-rotate_angle);
                    rotated = true;
                }
            }

            // Suppress processing if mouse hasn't actually moved.
            // This may cause problems if the camera moves outside of the
            // rotation above.
            if (x == mLastHoverMouseX && y == mLastHoverMouseY && !rotated)
            {
                return true;
            }
            mLastHoverMouseX = x;
            mLastHoverMouseY = y;

            // Suppress if mouse hasn't moved past the initial slop region
            // Reset once we start moving
            if (!mMouseOutsideSlop)
            {
                if (Math.Abs(mMouseDownX - x) < MOUSE_DRAG_SLOP && Math.Abs(mMouseDownY - y) < MOUSE_DRAG_SLOP)
                {
                    return true;
                }
                else
                {
                    // ...just went outside the slop region
                    mMouseOutsideSlop = true;
                    // If holding down shift, leave behind a copy.
                    if (mask == MASK_COPY)
                    {
                        // ...we're trying to make a copy
                        mHost.Send(ToolName, "duplicate");
                        mCopyMadeThisDrag = true;

                        // When we make the copy, we don't want to do any other processing.
                        // If so, the object will also be moved, and the copy will be offset.
                    }
                }
            }

            // pick the first object to constrain to grid w/ common origin
            // this is so we don't screw up groups
            if (!mObjectSelection.HasFirstMoveable)
            {
                // somehow we lost the object!
                return true;
            }

            // Compute unit vectors for arrow hit and a plane through that vector
            bool axis_exists = getManipAxis(mManipPart, out LLVector3 axis_f);        // TODO: move this

            LLVector3d axis_d = new LLVector3d(axis_f);

            LLVector3d current_pos_global = new LLVector3d(getPivotPoint());

            mSubdivisions = getSubdivisionLevel(getPivotPoint(), axis_f, getMinGridScale());

            // Project the cursor onto that plane
            getMousePointOnPlaneGlobal(out LLVector3d relative_move, x, y, current_pos_global, mManipNormal);
            relative_move -= mDragCursorStartGlobal;

            // You can't move more than some distance from your original mousedown point.
            if (mObjectSelection.MaxDrag >= 0f)
            {
                // <FS:CR> Aurora Sim (the library caps MaxDragDistance by LLWorld::getMaxDragDistance())
                float max_drag_distance = mObjectSelection.MaxDrag;

                if (relative_move.magVecSquared() > max_drag_distance * max_drag_distance)
                {
                    return true;
                }
            }

            double axis_magnitude = Dot(relative_move, axis_d);                    // dot product
            LLVector3d cursor_point_snap_line;

            double off_axis_magnitude;

            getMousePointOnPlaneGlobal(out cursor_point_snap_line, x, y, current_pos_global, LLVector3.Cross(mSnapOffsetAxis, axis_f));
            off_axis_magnitude = axis_exists ? Math.Abs(Dot(cursor_point_snap_line - current_pos_global, new LLVector3d(mSnapOffsetAxis))) : 0.0;

            if (mObjectSelection.GetBOOL("SnapEnabled"))
            {
                if (off_axis_magnitude > mSnapOffsetMeters)
                {
                    mInSnapRegime = true;
                    LLVector3 cursor_snap_agent = new LLVector3(cursor_point_snap_line);

                    float cursor_grid_dist = LLVector3.Dot(cursor_snap_agent - mGridOrigin, axis_f);

                    float snap_dist = getMinGridScale() / (2f * mSubdivisions);
                    float relative_snap_dist = (LLMathConst.llabs(cursor_grid_dist) + snap_dist) % (getMinGridScale() / mSubdivisions);
                    if (relative_snap_dist < snap_dist * 2f)
                    {
                        if (cursor_grid_dist > 0f)
                        {
                            cursor_grid_dist -= relative_snap_dist - snap_dist;
                        }
                        else
                        {
                            cursor_grid_dist += relative_snap_dist - snap_dist;
                        }
                    }

                    float object_start_on_axis = LLVector3.Dot(new LLVector3(mDragSelectionStartGlobal) - mGridOrigin, axis_f);
                    axis_magnitude = cursor_grid_dist - object_start_on_axis;
                }
                else if (mManipPart >= EManipPart.LL_YZ_PLANE && mManipPart <= EManipPart.LL_XY_PLANE)
                {
                    // subtract offset from object center
                    getMousePointOnPlaneGlobal(out LLVector3d cursor_point_global, x, y, current_pos_global, mManipNormal);
                    cursor_point_global -= (mDragCursorStartGlobal - mDragSelectionStartGlobal);

                    // snap to planar grid
                    LLVector3 cursor_point_agent = new LLVector3(cursor_point_global);
                    LLVector3 camera_plane_projection = mHost.CameraAtAxis;
                    camera_plane_projection -= LLVector3.projected_vec(camera_plane_projection, mManipNormal);
                    camera_plane_projection.normVec();
                    LLVector3 camera_projected_dir = camera_plane_projection;
                    camera_plane_projection.rotVec(~mGridRotation);
                    camera_plane_projection.scaleVec(mGridScale);
                    camera_plane_projection.abs();
                    float max_grid_scale;
                    if (camera_plane_projection.X > camera_plane_projection.Y &&
                        camera_plane_projection.X > camera_plane_projection.Z)
                    {
                        max_grid_scale = mGridScale.X;
                    }
                    else if (camera_plane_projection.Y > camera_plane_projection.Z)
                    {
                        max_grid_scale = mGridScale.Y;
                    }
                    else
                    {
                        max_grid_scale = mGridScale.Z;
                    }

                    float num_subdivisions = getSubdivisionLevel(getPivotPoint(), camera_projected_dir, max_grid_scale);

                    float grid_scale_a;
                    float grid_scale_b;
                    LLVector3 cursor_point_grid = (cursor_point_agent - mGridOrigin) * ~mGridRotation;

                    switch (mManipPart)
                    {
                        case EManipPart.LL_YZ_PLANE:
                            grid_scale_a = mGridScale.Y / num_subdivisions;
                            grid_scale_b = mGridScale.Z / num_subdivisions;
                            cursor_point_grid.Y -= fmod(cursor_point_grid.Y + grid_scale_a * 0.5f, grid_scale_a) - grid_scale_a * 0.5f;
                            cursor_point_grid.Z -= fmod(cursor_point_grid.Z + grid_scale_b * 0.5f, grid_scale_b) - grid_scale_b * 0.5f;
                            break;
                        case EManipPart.LL_XZ_PLANE:
                            grid_scale_a = mGridScale.X / num_subdivisions;
                            grid_scale_b = mGridScale.Z / num_subdivisions;
                            cursor_point_grid.X -= fmod(cursor_point_grid.X + grid_scale_a * 0.5f, grid_scale_a) - grid_scale_a * 0.5f;
                            cursor_point_grid.Z -= fmod(cursor_point_grid.Z + grid_scale_b * 0.5f, grid_scale_b) - grid_scale_b * 0.5f;
                            break;
                        case EManipPart.LL_XY_PLANE:
                            grid_scale_a = mGridScale.X / num_subdivisions;
                            grid_scale_b = mGridScale.Y / num_subdivisions;
                            cursor_point_grid.X -= fmod(cursor_point_grid.X + grid_scale_a * 0.5f, grid_scale_a) - grid_scale_a * 0.5f;
                            cursor_point_grid.Y -= fmod(cursor_point_grid.Y + grid_scale_b * 0.5f, grid_scale_b) - grid_scale_b * 0.5f;
                            break;
                        default:
                            break;
                    }
                    cursor_point_agent = (cursor_point_grid * mGridRotation) + mGridOrigin;
                    relative_move = new LLVector3d(cursor_point_agent - new LLVector3(mDragSelectionStartGlobal));
                    mInSnapRegime = true;
                }
                else
                {
                    mInSnapRegime = false;
                }
            }
            else
            {
                mInSnapRegime = false;
            }

            // Clamp to arrow direction
            // *FIX: does this apply anymore?
            if (!axis_exists)
            {
                axis_magnitude = relative_move.normalize();
                axis_d = relative_move;
                axis_d.normalize();
                axis_f = new LLVector3(axis_d);
            }

            LLVector3 clamped_relative_move_f = (float)axis_magnitude * axis_f; // scalar multiply

            // the library: the object loop (each moveable root to its saved position + the move)
            mHost.Send(ToolName, "translate", ("move", clamped_relative_move_f));
            return true;
        }

        public override void highlightManipulators(int x, int y)
        {
            mHighlightedPart = EManipPart.LL_NO_PART;

            if (mObjectSelection.Count == 0)
            {
                return;
            }

            LLVector3 object_position = getPivotPoint();

            LLQuaternion grid_rotation = mObjectSelection.GridRotation;

            LLVector3 relative_camera_dir;

            // the handle vertices are in the grid frame at the pivot: grid_rotation, then the translation
            bool hud = mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD;
            if (hud)
            {
                relative_camera_dir = new LLVector3(1f, 0f, 0f) * ~grid_rotation;
            }
            else
            {
                relative_camera_dir = (object_position - mHost.CameraOrigin) * ~grid_rotation;
                relative_camera_dir.normVec();
            }

            int numManips = 0;

            // edges
            mManipulatorVertices[numManips++] = new LLVector4(mArrowLengthMeters * MANIPULATOR_HOTSPOT_START, 0f, 0f, 1f);
            mManipulatorVertices[numManips++] = new LLVector4(mArrowLengthMeters * MANIPULATOR_HOTSPOT_END, 0f, 0f, 1f);

            mManipulatorVertices[numManips++] = new LLVector4(0f, mArrowLengthMeters * MANIPULATOR_HOTSPOT_START, 0f, 1f);
            mManipulatorVertices[numManips++] = new LLVector4(0f, mArrowLengthMeters * MANIPULATOR_HOTSPOT_END, 0f, 1f);

            mManipulatorVertices[numManips++] = new LLVector4(0f, 0f, mArrowLengthMeters * MANIPULATOR_HOTSPOT_START, 1f);
            mManipulatorVertices[numManips++] = new LLVector4(0f, 0f, mArrowLengthMeters * MANIPULATOR_HOTSPOT_END, 1f);

            mManipulatorVertices[numManips++] = new LLVector4(mArrowLengthMeters * -MANIPULATOR_HOTSPOT_START, 0f, 0f, 1f);
            mManipulatorVertices[numManips++] = new LLVector4(mArrowLengthMeters * -MANIPULATOR_HOTSPOT_END, 0f, 0f, 1f);

            mManipulatorVertices[numManips++] = new LLVector4(0f, mArrowLengthMeters * -MANIPULATOR_HOTSPOT_START, 0f, 1f);
            mManipulatorVertices[numManips++] = new LLVector4(0f, mArrowLengthMeters * -MANIPULATOR_HOTSPOT_END, 0f, 1f);

            mManipulatorVertices[numManips++] = new LLVector4(0f, 0f, mArrowLengthMeters * -MANIPULATOR_HOTSPOT_START, 1f);
            mManipulatorVertices[numManips++] = new LLVector4(0f, 0f, mArrowLengthMeters * -MANIPULATOR_HOTSPOT_END, 1f);

            int num_arrow_manips = numManips;

            // planar manipulators
            bool planar_manip_yz_visible = false;
            bool planar_manip_xz_visible = false;
            bool planar_manip_xy_visible = false;

            mManipulatorVertices[numManips++] = scaleVec(new LLVector4(0f, mPlaneManipOffsetMeters * (1f - PLANE_TICK_SIZE * 0.5f), mPlaneManipOffsetMeters * (1f - PLANE_TICK_SIZE * 0.5f), 1f), mPlaneManipPositions);
            mManipulatorVertices[numManips++] = scaleVec(new LLVector4(0f, mPlaneManipOffsetMeters * (1f + PLANE_TICK_SIZE * 0.5f), mPlaneManipOffsetMeters * (1f + PLANE_TICK_SIZE * 0.5f), 1f), mPlaneManipPositions);
            if (LLMathConst.llabs(relative_camera_dir.X) > MIN_PLANE_MANIP_DOT_PRODUCT)
            {
                planar_manip_yz_visible = true;
            }

            mManipulatorVertices[numManips++] = scaleVec(new LLVector4(mPlaneManipOffsetMeters * (1f - PLANE_TICK_SIZE * 0.5f), 0f, mPlaneManipOffsetMeters * (1f - PLANE_TICK_SIZE * 0.5f), 1f), mPlaneManipPositions);
            mManipulatorVertices[numManips++] = scaleVec(new LLVector4(mPlaneManipOffsetMeters * (1f + PLANE_TICK_SIZE * 0.5f), 0f, mPlaneManipOffsetMeters * (1f + PLANE_TICK_SIZE * 0.5f), 1f), mPlaneManipPositions);
            if (LLMathConst.llabs(relative_camera_dir.Y) > MIN_PLANE_MANIP_DOT_PRODUCT)
            {
                planar_manip_xz_visible = true;
            }

            mManipulatorVertices[numManips++] = scaleVec(new LLVector4(mPlaneManipOffsetMeters * (1f - PLANE_TICK_SIZE * 0.5f), mPlaneManipOffsetMeters * (1f - PLANE_TICK_SIZE * 0.5f), 0f, 1f), mPlaneManipPositions);
            mManipulatorVertices[numManips++] = scaleVec(new LLVector4(mPlaneManipOffsetMeters * (1f + PLANE_TICK_SIZE * 0.5f), mPlaneManipOffsetMeters * (1f + PLANE_TICK_SIZE * 0.5f), 0f, 1f), mPlaneManipPositions);
            if (LLMathConst.llabs(relative_camera_dir.Z) > MIN_PLANE_MANIP_DOT_PRODUCT)
            {
                planar_manip_xy_visible = true;
            }

            // Project up to 9 manipulators to screen space 2*X, 2*Y, 2*Z, 3*planes
            var projected_manipulators = new List<ManipulatorHandle>(9);

            for (int i = 0; i < num_arrow_manips; i += 2)
            {
                projected_manipulators.Add(new ManipulatorHandle(
                    project(mManipulatorVertices[i], object_position, grid_rotation),
                    project(mManipulatorVertices[i + 1], object_position, grid_rotation),
                    MANIPULATOR_IDS[i / 2],
                    10f)); // 10 pixel hotspot for arrows
            }

            if (planar_manip_yz_visible)
            {
                int i = num_arrow_manips;
                projected_manipulators.Add(new ManipulatorHandle(
                    project(mManipulatorVertices[i], object_position, grid_rotation),
                    project(mManipulatorVertices[i + 1], object_position, grid_rotation),
                    MANIPULATOR_IDS[i / 2],
                    20f)); // 20 pixels for planar manipulators
            }

            if (planar_manip_xz_visible)
            {
                int i = num_arrow_manips + 2;
                projected_manipulators.Add(new ManipulatorHandle(
                    project(mManipulatorVertices[i], object_position, grid_rotation),
                    project(mManipulatorVertices[i + 1], object_position, grid_rotation),
                    MANIPULATOR_IDS[i / 2],
                    20f)); // 20 pixels for planar manipulators
            }

            if (planar_manip_xy_visible)
            {
                int i = num_arrow_manips + 4;
                projected_manipulators.Add(new ManipulatorHandle(
                    project(mManipulatorVertices[i], object_position, grid_rotation),
                    project(mManipulatorVertices[i + 1], object_position, grid_rotation),
                    MANIPULATOR_IDS[i / 2],
                    20f)); // 20 pixels for planar manipulators
            }

            float half_width = mHost.WorldViewWidthScaled / 2f;
            float half_height = mHost.WorldViewHeightScaled / 2f;
            LLVector2 mousePos = new LLVector2(x - half_width, y - half_height);

            // Keep order consistent with insertion via stable_sort (ClosestToCamera)
            StableSort(projected_manipulators);

            foreach (ManipulatorHandle manipulator in projected_manipulators)
            {
                LLVector2 manip_start_2d = new LLVector2(manipulator.mStartPosition.X * half_width, manipulator.mStartPosition.Y * half_height);
                LLVector2 manip_end_2d = new LLVector2(manipulator.mEndPosition.X * half_width, manipulator.mEndPosition.Y * half_height);
                LLVector2 manip_dir = manip_end_2d - manip_start_2d;

                LLVector2 mouse_delta = mousePos - manip_start_2d;

                float manip_length = manip_dir.normVec();

                float mouse_pos_manip = mouse_delta * manip_dir;
                float mouse_dist_manip_squared = mouse_delta.magVecSquared() - (mouse_pos_manip * mouse_pos_manip);

                if (mouse_pos_manip > 0f &&
                    mouse_pos_manip < manip_length &&
                    mouse_dist_manip_squared < manipulator.mHotSpotRadius * manipulator.mHotSpotRadius)
                {
                    mHighlightedPart = manipulator.mManipID;
                    break;
                }
            }
        }

        // transform.initRotTrans(grid_rotation, object_position); transform *= modelView * projMatrix (or the HUD's
        // OGL_TO_CFR and window scale); vertex * transform / w
        private LLVector3 project(LLVector4 v, LLVector3 object_position, LLQuaternion grid_rotation)
        {
            LLVector3 local = new LLVector3(v.X, v.Y, v.Z);
            LLVector3 agent = (local * grid_rotation) + object_position;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                // LLMatrix4 cfr(OGL_TO_CFR_ROTATION); window_scale (zoom_level / aspect, zoom_level, 0):
                // HUD x (depth) -> -z, y (left) -> -x, z (up) -> y
                float zoom_level = 2f * mObjectSelection.HudZoom;
                return new LLVector3(-agent.Y * zoom_level / mHost.CameraAspect, agent.Z * zoom_level, 0f);
            }
            return mHost.ProjectToNdc(agent);
        }

        private static LLVector4 scaleVec(LLVector4 a, LLVector4 b) => new LLVector4(a.X * b.X, a.Y * b.Y, a.Z * b.Z, a.W * b.W);

        private static void StableSort(List<ManipulatorHandle> list)
        {
            // insertion sort: stable, and there are at most 9
            for (int i = 1; i < list.Count; i++)
            {
                ManipulatorHandle item = list[i];
                int j = i - 1;
                while (j >= 0 && list[j].mEndPosition.Z > item.mEndPosition.Z)
                {
                    list[j + 1] = list[j];
                    j--;
                }
                list[j + 1] = item;
            }
        }

        private static float fmod(float a, float b) => a % b;

        private float getMinGridScale()
        {
            float scale;
            switch (mManipPart)
            {
                case EManipPart.LL_NO_PART:
                default:
                    scale = 1f;
                    break;
                case EManipPart.LL_X_ARROW:
                    scale = mGridScale.X;
                    break;
                case EManipPart.LL_Y_ARROW:
                    scale = mGridScale.Y;
                    break;
                case EManipPart.LL_Z_ARROW:
                    scale = mGridScale.Z;
                    break;
                case EManipPart.LL_YZ_PLANE:
                    scale = LLMathConst.llmin(mGridScale.Y, mGridScale.Z);
                    break;
                case EManipPart.LL_XZ_PLANE:
                    scale = LLMathConst.llmin(mGridScale.X, mGridScale.Z);
                    break;
                case EManipPart.LL_XY_PLANE:
                    scale = LLMathConst.llmin(mGridScale.X, mGridScale.Y);
                    break;
            }

            return scale;
        }

        public override bool handleMouseUp(int x, int y, int mask)
        {
            // first, perform normal processing in case this was a quick-click
            handleHover(x, y, mask);

            if (hasMouseCapture())
            {
                // make sure arrow colors go back to normal
                mManipPart = EManipPart.LL_NO_PART;

                // the library: enableSilhouette(true), sendMultipleUpdate(UPD_POSITION),
                // saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK)
                mHost.Send(ToolName, "end");

                mInSnapRegime = false;
            }

            mWarningNoDragCopy = false;   // <FS:Zi> Warning when trying to duplicate while in edit linked parts/select face mode
            setMouseCapture(false);       // LLManip::handleMouseUp
            return true;
        }

        public override void render(ManipGL gl)
        {
            gGL = gl;
            gGL.matrixModeModelview();
            gGL.pushMatrix();
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                float zoom = mObjectSelection.HudZoom;
                gGL.scalef(zoom, zoom, zoom);
            }
            using (gGL.DepthTest(true, false))
            {
                renderGuidelines(gl);
            }
            {
                renderTranslationHandles();
                renderSnapGuides();
            }
            gGL.popMatrix();

            renderText();
        }

        private void renderSnapGuides()
        {
            if (!mObjectSelection.GetBOOL("SnapEnabled"))
            {
                return;
            }

            float max_subdivisions = sGridMaxSubdivisionLevel;
            float line_alpha = mObjectSelection.GetF32("GridOpacity", 0.7f);

            using var gls_depth_outer = gGL.DepthTest(true);
            LLVector3 translate_axis;

            if (mManipPart == EManipPart.LL_NO_PART)
            {
                return;
            }

            if (!mObjectSelection.HasFirstMoveable)
            {
                return;
            }

            updateGridSettings();

            float smallest_grid_unit_scale = getMinGridScale() / max_subdivisions;
            LLVector3 grid_origin = mObjectSelection.GridOrigin;
            LLVector3 grid_scale = mObjectSelection.GridScale;
            LLQuaternion grid_rotation = mObjectSelection.GridRotation;

            LLVector3 saved_selection_center = getSavedPivotPoint();
            LLVector3 selection_center = getPivotPoint();

            //pick appropriate projection plane for snap rulers according to relative camera position
            if (mManipPart >= EManipPart.LL_X_ARROW && mManipPart <= EManipPart.LL_Z_ARROW)
            {
                // (highlightIntersection is #if 0 in Firestorm)
                getManipAxis(mManipPart, out translate_axis);

                LLVector3 at_axis_abs;
                if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                {
                    at_axis_abs = LLVector3.x_axis * ~grid_rotation;
                }
                else
                {
                    at_axis_abs = saved_selection_center - mHost.CameraOrigin;
                    at_axis_abs.normVec();

                    at_axis_abs = at_axis_abs * ~grid_rotation;
                }
                at_axis_abs.abs();

                if (at_axis_abs.X > at_axis_abs.Y && at_axis_abs.X > at_axis_abs.Z)
                {
                    if (mManipPart == EManipPart.LL_Y_ARROW)
                    {
                        mSnapOffsetAxis = LLVector3.z_axis;
                    }
                    else if (mManipPart == EManipPart.LL_Z_ARROW)
                    {
                        mSnapOffsetAxis = LLVector3.y_axis;
                    }
                    else if (at_axis_abs.Y > at_axis_abs.Z)
                    {
                        mSnapOffsetAxis = LLVector3.z_axis;
                    }
                    else
                    {
                        mSnapOffsetAxis = LLVector3.y_axis;
                    }
                }
                else if (at_axis_abs.Y > at_axis_abs.Z)
                {
                    if (mManipPart == EManipPart.LL_X_ARROW)
                    {
                        mSnapOffsetAxis = LLVector3.z_axis;
                    }
                    else if (mManipPart == EManipPart.LL_Z_ARROW)
                    {
                        mSnapOffsetAxis = LLVector3.x_axis;
                    }
                    else if (at_axis_abs.X > at_axis_abs.Z)
                    {
                        mSnapOffsetAxis = LLVector3.z_axis;
                    }
                    else
                    {
                        mSnapOffsetAxis = LLVector3.x_axis;
                    }
                }
                else
                {
                    if (mManipPart == EManipPart.LL_X_ARROW)
                    {
                        mSnapOffsetAxis = LLVector3.y_axis;
                    }
                    else if (mManipPart == EManipPart.LL_Y_ARROW)
                    {
                        mSnapOffsetAxis = LLVector3.x_axis;
                    }
                    else if (at_axis_abs.X > at_axis_abs.Y)
                    {
                        mSnapOffsetAxis = LLVector3.y_axis;
                    }
                    else
                    {
                        mSnapOffsetAxis = LLVector3.x_axis;
                    }
                }

                mSnapOffsetAxis = mSnapOffsetAxis * grid_rotation;

                float guide_size_meters;

                if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                {
                    guide_size_meters = 1f / mObjectSelection.HudZoom;
                    mSnapOffsetMeters = mArrowLengthMeters * 1.5f;
                }
                else
                {
                    LLVector3 cam_to_selection = getPivotPoint() - mHost.CameraOrigin;
                    float current_range = cam_to_selection.normVec();
                    guide_size_meters = SNAP_GUIDE_SCREEN_SIZE * mHost.WorldViewHeightRaw * current_range / mHost.PixelMeterRatio;

                    float fraction_of_fov = mAxisArrowLength / (float)mHost.ViewHeightInPixels;
                    float apparent_angle = fraction_of_fov * mHost.CameraView;  // radians
                    float offset_at_camera = MathF.Tan(apparent_angle) * 1.5f;
                    float range = LLVector3.dist_vec(mObjectSelection.FirstMoveableSavedPosition, mHost.CameraOrigin);
                    mSnapOffsetMeters = range * offset_at_camera;
                }

                LLVector3 tick_start;
                LLVector3 tick_end;

                // how far away from grid origin is the selection along the axis of translation?
                float dist_grid_axis = LLVector3.Dot(selection_center - mGridOrigin, translate_axis);
                // find distance to nearest smallest grid unit
                float offset_nearest_grid_unit = dist_grid_axis % smallest_grid_unit_scale;
                // how many smallest grid units are we away from largest grid scale?
                int sub_div_offset = LLMathConst.ll_round(((dist_grid_axis - offset_nearest_grid_unit) % (getMinGridScale() / sGridMinSubdivisionLevel)) / smallest_grid_unit_scale);
                int num_ticks_per_side = Math.Max(1, LLMathConst.llfloor(0.5f * guide_size_meters / smallest_grid_unit_scale));

                using var gls_depth_off = gGL.DepthTest(false);

                for (int pass = 0; pass < 3; pass++)
                {
                    LLColor4 line_color = setupSnapGuideRenderPass(pass);
                    using var gls_depth = gGL.DepthTest(pass != 1);

                    gGL.begin(ManipGL.Mode.LINES);
                    {
                        LLVector3 line_start = selection_center + (mSnapOffsetMeters * mSnapOffsetAxis) + (translate_axis * (guide_size_meters * 0.5f + offset_nearest_grid_unit));
                        LLVector3 line_end = selection_center + (mSnapOffsetMeters * mSnapOffsetAxis) - (translate_axis * (guide_size_meters * 0.5f + offset_nearest_grid_unit));
                        LLVector3 line_mid = (line_start + line_end) * 0.5f;

                        gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A * 0.2f);
                        gGL.vertex3fv(line_start);
                        gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A);
                        gGL.vertex3fv(line_mid);
                        gGL.vertex3fv(line_mid);
                        gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A * 0.2f);
                        gGL.vertex3fv(line_end);

                        line_start = selection_center + (mSnapOffsetAxis * -mSnapOffsetMeters) + (translate_axis * guide_size_meters * 0.5f);
                        line_end = selection_center + (mSnapOffsetAxis * -mSnapOffsetMeters) - (translate_axis * guide_size_meters * 0.5f);
                        line_mid = (line_start + line_end) * 0.5f;

                        gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A * 0.2f);
                        gGL.vertex3fv(line_start);
                        gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A);
                        gGL.vertex3fv(line_mid);
                        gGL.vertex3fv(line_mid);
                        gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A * 0.2f);
                        gGL.vertex3fv(line_end);

                        for (int i = -num_ticks_per_side; i <= num_ticks_per_side; i++)
                        {
                            tick_start = selection_center + (translate_axis * (smallest_grid_unit_scale * (float)i - offset_nearest_grid_unit));

                            // add in off-axis offset
                            tick_start += (mSnapOffsetAxis * mSnapOffsetMeters);

                            float tick_scale = 1f;
                            for (float division_level = max_subdivisions; division_level >= sGridMinSubdivisionLevel; division_level /= 2f)
                            {
                                if ((float)(i + sub_div_offset) % division_level == 0f)
                                {
                                    break;
                                }
                                tick_scale *= 0.7f;
                            }

                            tick_end = tick_start + (mSnapOffsetAxis * mSnapOffsetMeters * tick_scale);

                            gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A);
                            gGL.vertex3fv(tick_start);
                            gGL.vertex3fv(tick_end);

                            tick_start = selection_center + (mSnapOffsetAxis * -mSnapOffsetMeters) +
                                (translate_axis * (getMinGridScale() / (float)(max_subdivisions) * (float)i - offset_nearest_grid_unit));
                            tick_end = tick_start - (mSnapOffsetAxis * mSnapOffsetMeters * tick_scale);

                            gGL.vertex3fv(tick_start);
                            gGL.vertex3fv(tick_end);
                        }
                    }
                    gGL.end();

                    if (mInSnapRegime)
                    {
                        LLVector3 line_start = selection_center - mSnapOffsetAxis * mSnapOffsetMeters;
                        LLVector3 line_end = selection_center + mSnapOffsetAxis * mSnapOffsetMeters;

                        gGL.begin(ManipGL.Mode.LINES);
                        {
                            gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A);

                            gGL.vertex3fv(line_start);
                            gGL.vertex3fv(line_end);
                        }
                        gGL.end();

                        // draw snap guide arrow
                        gGL.begin(ManipGL.Mode.TRIANGLES);
                        {
                            gGL.color4f(line_color.R, line_color.G, line_color.B, line_color.A);

                            LLVector3 arrow_dir;
                            LLVector3 arrow_span = translate_axis;

                            arrow_dir = -mSnapOffsetAxis;
                            gGL.vertex3fv(line_start + arrow_dir * mConeSize * SNAP_ARROW_SCALE);
                            gGL.vertex3fv(line_start + arrow_span * mConeSize * SNAP_ARROW_SCALE);
                            gGL.vertex3fv(line_start - arrow_span * mConeSize * SNAP_ARROW_SCALE);

                            arrow_dir = mSnapOffsetAxis;
                            gGL.vertex3fv(line_end + arrow_dir * mConeSize * SNAP_ARROW_SCALE);
                            gGL.vertex3fv(line_end + arrow_span * mConeSize * SNAP_ARROW_SCALE);
                            gGL.vertex3fv(line_end - arrow_span * mConeSize * SNAP_ARROW_SCALE);
                        }
                        gGL.end();
                    }
                }
                gGL.ShadowViewport = false;
                gGL.LineWidth = 1f;

                sub_div_offset = LLMathConst.ll_round(((dist_grid_axis - offset_nearest_grid_unit) % (getMinGridScale() * 32f)) / smallest_grid_unit_scale);

                LLVector2 screen_translate_axis = new LLVector2(
                    LLMathConst.llabs(LLVector3.Dot(translate_axis, mHost.CameraLeftAxis)),
                    LLMathConst.llabs(LLVector3.Dot(translate_axis, mHost.CameraUpAxis)));
                screen_translate_axis.normVec();

                int tick_label_spacing = LLMathConst.ll_round(screen_translate_axis * sTickLabelSpacing);

                // render tickmark values
                for (int i = -num_ticks_per_side; i <= num_ticks_per_side; i++)
                {
                    LLVector3 tick_pos = selection_center + (translate_axis * ((smallest_grid_unit_scale * (float)i) - offset_nearest_grid_unit));
                    float alpha = line_alpha * (1f - (0.5f * ((float)Math.Abs(i) / (float)num_ticks_per_side)));

                    float tick_scale = 1f;
                    for (float division_level = max_subdivisions; division_level >= sGridMinSubdivisionLevel; division_level /= 2f)
                    {
                        if ((float)(i + sub_div_offset) % division_level == 0f)
                        {
                            break;
                        }
                        tick_scale *= 0.7f;
                    }

                    if ((float)(i + sub_div_offset) % (max_subdivisions / getSubdivisionLevel(tick_pos, translate_axis, getMinGridScale(), tick_label_spacing)) == 0f)
                    {
                        float snap_offset_meters;

                        if (LLVector3.Dot(mSnapOffsetAxis, mHost.CameraUpAxis) > 0f)
                        {
                            snap_offset_meters = mSnapOffsetMeters;
                        }
                        else
                        {
                            snap_offset_meters = -mSnapOffsetMeters;
                        }
                        LLVector3 text_origin = selection_center +
                                (translate_axis * ((smallest_grid_unit_scale * (float)i) - offset_nearest_grid_unit)) +
                                    (mSnapOffsetAxis * snap_offset_meters * (1f + tick_scale));

                        LLVector3 tick_offset = (tick_pos - mGridOrigin) * ~mGridRotation;
                        float offset_val = 0.5f * Component(tick_offset, ARROW_TO_AXIS[(int)mManipPart]) / getMinGridScale();
                        EGridMode grid_mode = mObjectSelection.GridMode;
                        float text_highlight = 0.8f;
                        if (i - LLMathConst.ll_round(offset_nearest_grid_unit / smallest_grid_unit_scale) == 0 && mInSnapRegime)
                        {
                            text_highlight = 1f;
                        }

                        if (grid_mode == EGridMode.GRID_MODE_WORLD)
                        {
                            // rescale units to meters from multiple of grid scale
                            offset_val *= 2f * Component(grid_scale, ARROW_TO_AXIS[(int)mManipPart]);
                            renderTickValue(text_origin, offset_val, "m", new LLColor4(text_highlight, text_highlight, text_highlight, alpha));
                        }
                        else
                        {
                            renderTickValue(text_origin, offset_val, "x", new LLColor4(text_highlight, text_highlight, text_highlight, alpha));
                        }
                    }
                }
                if (mObjectSelection.SelectType != ESelectType.SELECT_TYPE_HUD)
                {
                    // render helpful text
                    if (helpTextElapsed() < sHelpTextVisibleTime + sHelpTextFadeTime && sNumTimesHelpTextShown < sMaxTimesShowHelpText)
                    {
                        float snap_offset_meters_up;
                        if (LLVector3.Dot(mSnapOffsetAxis, mHost.CameraUpAxis) > 0f)
                        {
                            snap_offset_meters_up = mSnapOffsetMeters;
                        }
                        else
                        {
                            snap_offset_meters_up = -mSnapOffsetMeters;
                        }

                        LLVector3 selection_center_start = getSavedPivotPoint();

                        LLVector3 help_text_pos = selection_center_start + (snap_offset_meters_up * 3f * mSnapOffsetAxis);

                        string help_text = mObjectSelection.GetString("manip_hint1");
                        LLColor4 help_text_color = LLColor4.white;
                        help_text_color.A = LLMathConst.clamp_rescale(helpTextElapsed(), sHelpTextVisibleTime, sHelpTextVisibleTime + sHelpTextFadeTime, line_alpha, 0f);
                        gGL.hudText(help_text, help_text_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, help_text_color, false);
                        help_text = mObjectSelection.GetString("manip_hint2");
                        help_text_pos -= mHost.CameraUpAxis * mSnapOffsetMeters * 0.2f;
                        gGL.hudText(help_text, help_text_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, help_text_color, false);
                    }
                }
            }
            else
            {
                // render gridlines for planar snapping

                float u = 0, v = 0;
                LLVector3 grid_center = selection_center - grid_origin;
                float usc = 1;
                float vsc = 1;

                grid_center = grid_center * ~grid_rotation;

                switch (mManipPart)
                {
                    case EManipPart.LL_YZ_PLANE:
                        u = grid_center.Y;
                        v = grid_center.Z;
                        usc = grid_scale.Y;
                        vsc = grid_scale.Z;
                        break;
                    case EManipPart.LL_XZ_PLANE:
                        u = grid_center.X;
                        v = grid_center.Z;
                        usc = grid_scale.X;
                        vsc = grid_scale.Z;
                        break;
                    case EManipPart.LL_XY_PLANE:
                        u = grid_center.X;
                        v = grid_center.Y;
                        usc = grid_scale.X;
                        vsc = grid_scale.Y;
                        break;
                    default:
                        break;
                }

                // (highlightIntersection is #if 0 in Firestorm)

                gGL.pushMatrix();

                gGL.translatef(selection_center.X, selection_center.Y, selection_center.Z);
                gGL.rotate(grid_rotation);

                float sz = mGridSizeMeters;
                float tiles = sz;

                gGL.matrixModeTexture();
                gGL.pushMatrix();
                usc = 1.0f / usc;
                vsc = 1.0f / vsc;

                while (usc > vsc * 4.0f)
                {
                    usc *= 0.5f;
                }
                while (vsc > usc * 4.0f)
                {
                    vsc *= 0.5f;
                }

                gGL.scalef(usc, vsc, 1.0f);
                gGL.translatef(u, v, 0);

                float a = line_alpha;

                {
                    //draw grid behind objects
                    using var gls_depth = gGL.DepthTest(true, false);

                    {
                        {
                            using var gls_depth_g = gGL.DepthTest(true, false, ManipDepthFunc.Greater);
                            gGL.GridTexture = true;
                            gGL.Blend = ManipBlend.ZeroOneMinusSrcAlpha;
                            renderGrid(u, v, tiles, 0.9f, 0.9f, 0.9f, a * 0.15f);
                            gGL.Blend = ManipBlend.Alpha;
                        }

                        {
                            //draw black overlay
                            gGL.GridTexture = false;
                            renderGrid(u, v, tiles, 0.0f, 0.0f, 0.0f, a * 0.16f);

                            //draw grid top
                            gGL.GridTexture = true;
                            renderGrid(u, v, tiles, 1, 1, 1, a);
                            gGL.GridTexture = false;

                            gGL.popMatrix();
                            gGL.matrixModeModelview();
                            gGL.popMatrix();
                        }

                        {
                            using var gls_depth_r = gGL.DepthTest(true, false);
                            renderGuidelines(gGL);
                        }

                        {
                            using var gls_depth_r = gGL.DepthTest(true, false, ManipDepthFunc.Greater);

                            switch (mManipPart)
                            {
                                case EManipPart.LL_YZ_PLANE:
                                    renderGuidelines(gGL, false, true, true);
                                    break;
                                case EManipPart.LL_XZ_PLANE:
                                    renderGuidelines(gGL, true, false, true);
                                    break;
                                case EManipPart.LL_XY_PLANE:
                                    renderGuidelines(gGL, true, true, false);
                                    break;
                                default:
                                    break;
                            }
                        }
                    }
                }
            }
        }

        private void renderGrid(float x, float y, float size, float r, float g, float b, float a)
        {
            float d = size * 0.5f;

            for (float xx = -size - d; xx < size + d; xx += d)
            {
                gGL.begin(ManipGL.Mode.TRIANGLE_STRIP);
                for (float yy = -size - d; yy < size + d; yy += d)
                {
                    float dx, dy, da;

                    dx = xx; dy = yy;
                    da = MathF.Sqrt(LLMathConst.llmax(0.0f, 1.0f - MathF.Sqrt(dx * dx + dy * dy) / size)) * a;
                    gGL.texCoord2f(dx, dy);
                    renderGridVert(dx, dy, r, g, b, da);

                    dx = xx + d; dy = yy;
                    da = MathF.Sqrt(LLMathConst.llmax(0.0f, 1.0f - MathF.Sqrt(dx * dx + dy * dy) / size)) * a;
                    gGL.texCoord2f(dx, dy);
                    renderGridVert(dx, dy, r, g, b, da);

                    dx = xx; dy = yy + d;
                    da = MathF.Sqrt(LLMathConst.llmax(0.0f, 1.0f - MathF.Sqrt(dx * dx + dy * dy) / size)) * a;
                    gGL.texCoord2f(dx, dy);
                    renderGridVert(dx, dy, r, g, b, da);

                    dx = xx + d; dy = yy + d;
                    da = MathF.Sqrt(LLMathConst.llmax(0.0f, 1.0f - MathF.Sqrt(dx * dx + dy * dy) / size)) * a;
                    gGL.texCoord2f(dx, dy);
                    renderGridVert(dx, dy, r, g, b, da);
                }
                gGL.end();
            }
        }

        private void renderText()
        {
            if (mObjectSelection.RootCount > 0 && !mObjectSelection.IsAttachment)
            {
                LLVector3 pos = getPivotPoint();
                renderXYZ(pos);
            }
            else
            {
                if (mObjectSelection.HasRoot)
                {
                    renderXYZ(mObjectSelection.RootPositionEdit);
                }
            }
        }

        private void renderTranslationHandles()
        {
            LLQuaternion grid_rotation = mObjectSelection.GridRotation;
            using var gls_depth = gGL.DepthTest(false);

            LLVector3 at_axis;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                at_axis = LLVector3.x_axis * ~grid_rotation;
            }
            else
            {
                at_axis = mHost.CameraAtAxis * ~grid_rotation;
            }

            mPlaneManipPositions.X = at_axis.X > 0f ? 1f : -1f;
            mPlaneManipPositions.Y = at_axis.Y > 0f ? 1f : -1f;
            mPlaneManipPositions.Z = at_axis.Z > 0f ? 1f : -1f;

            if (!mObjectSelection.HasFirstMoveable) return;

            LLVector3 selection_center = getPivotPoint();

            // Drag handles
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                mArrowLengthMeters = mAxisArrowLength / mHost.WorldViewHeightRaw;
                mArrowLengthMeters /= mObjectSelection.HudZoom;
            }
            else
            {
                LLVector3 camera_pos_agent = mHost.CameraOrigin;
                float range = LLVector3.dist_vec(camera_pos_agent, selection_center);
                float range_from_agent = LLVector3.dist_vec(mObjectSelection.AgentPosition, selection_center);

                // Don't draw handles if you're too far away
                if (mObjectSelection.MaxSelect >= 0f)
                {
                    if (range_from_agent > mObjectSelection.MaxSelect)
                    {
                        return;
                    }
                }

                if (range > 0.001f)
                {
                    // range != zero
                    float fraction_of_fov = mAxisArrowLength / (float)mHost.ViewHeightInPixels;
                    float apparent_angle = fraction_of_fov * mHost.CameraView;  // radians
                    mArrowLengthMeters = range * MathF.Tan(apparent_angle);
                }
                else
                {
                    // range == zero
                    mArrowLengthMeters = 1.0f;
                }
            }
            //Assume that UI scale factor is equivalent for X and Y axis
            float ui_scale_factor = mHost.UiScale;
            mArrowLengthMeters *= ui_scale_factor;

            // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
            mArrowLengthMeters *= getUserEditHandleScaling();
            // </FS:AR> [FIRE-36909]

            mPlaneManipOffsetMeters = mArrowLengthMeters * 1.8f;
            mGridSizeMeters = mObjectSelection.GetF32("GridDrawSize", 12f);
            mConeSize = mArrowLengthMeters / 4f;

            gGL.matrixModeModelview();
            gGL.pushMatrix();
            {
                gGL.translatef(selection_center.X, selection_center.Y, selection_center.Z);

                gGL.rotate(grid_rotation);

                LLQuaternion invRotation = ~grid_rotation;

                LLVector3 relative_camera_dir;

                if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                {
                    relative_camera_dir = LLVector3.x_axis * invRotation;
                }
                else
                {
                    relative_camera_dir = (selection_center - mHost.CameraOrigin) * invRotation;
                }
                relative_camera_dir.normVec();

                {
                    LLColor4 color1;
                    LLColor4 color2;

                    // update manipulator sizes
                    float interpolant = Smooth.getInterpolant(MANIPULATOR_SCALE_HALF_LIFE);
                    for (int index = 0; index < 3; index++)
                    {
                        float arrow, plane;
                        if (index == mManipPart - EManipPart.LL_X_ARROW || index == mHighlightedPart - EManipPart.LL_X_ARROW)
                        {
                            arrow = LLMathConst.lerp(Component(mArrowScales, index), SELECTED_ARROW_SCALE, interpolant);
                            plane = LLMathConst.lerp(Component(mPlaneScales, index), 1f, interpolant);
                        }
                        else if (index == mManipPart - EManipPart.LL_YZ_PLANE || index == mHighlightedPart - EManipPart.LL_YZ_PLANE)
                        {
                            arrow = LLMathConst.lerp(Component(mArrowScales, index), 1f, interpolant);
                            plane = LLMathConst.lerp(Component(mPlaneScales, index), SELECTED_ARROW_SCALE, interpolant);
                        }
                        else
                        {
                            arrow = LLMathConst.lerp(Component(mArrowScales, index), 1f, interpolant);
                            plane = LLMathConst.lerp(Component(mPlaneScales, index), 1f, interpolant);
                        }
                        SetComponent(ref mArrowScales, index, arrow);
                        SetComponent(ref mPlaneScales, index, plane);
                    }

                    if ((mManipPart == EManipPart.LL_NO_PART || mManipPart == EManipPart.LL_YZ_PLANE) && LLMathConst.llabs(relative_camera_dir.X) > MIN_PLANE_MANIP_DOT_PRODUCT)
                    {
                        // render YZ plane manipulator
                        gGL.pushMatrix();
                        gGL.scalef(mPlaneManipPositions.X, mPlaneManipPositions.Y, mPlaneManipPositions.Z);
                        gGL.translatef(0f, mPlaneManipOffsetMeters, mPlaneManipOffsetMeters);
                        gGL.scalef(mPlaneScales.X, mPlaneScales.X, mPlaneScales.X);
                        if (mHighlightedPart == EManipPart.LL_YZ_PLANE)
                        {
                            color1 = getUserEditColor(VY);
                            color2 = getUserEditColor(VZ);
                        }
                        else
                        {
                            color1 = getUserEditColor(VY, 0.6f);
                            color2 = getUserEditColor(VZ, 0.6f);
                        }
                        gGL.begin(ManipGL.Mode.TRIANGLES);
                        {
                            gGL.color4fv(color1);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f));
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.75f));
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f));

                            gGL.color4fv(color2);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f));
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.75f), mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f));
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f));
                        }
                        gGL.end();

                        gGL.LineWidth = 3.0f;
                        gGL.begin(ManipGL.Mode.LINES);
                        {
                            gGL.color4f(0f, 0f, 0f, 0.3f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.1f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.4f);

                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.1f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.4f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f);
                        }
                        gGL.end();
                        gGL.LineWidth = 1.0f;
                        gGL.popMatrix();
                    }

                    if ((mManipPart == EManipPart.LL_NO_PART || mManipPart == EManipPart.LL_XZ_PLANE) && LLMathConst.llabs(relative_camera_dir.Y) > MIN_PLANE_MANIP_DOT_PRODUCT)
                    {
                        // render XZ plane manipulator
                        gGL.pushMatrix();
                        gGL.scalef(mPlaneManipPositions.X, mPlaneManipPositions.Y, mPlaneManipPositions.Z);
                        gGL.translatef(mPlaneManipOffsetMeters, 0f, mPlaneManipOffsetMeters);
                        gGL.scalef(mPlaneScales.Y, mPlaneScales.Y, mPlaneScales.Y);
                        if (mHighlightedPart == EManipPart.LL_XZ_PLANE)
                        {
                            color1 = getUserEditColor(VZ);
                            color2 = getUserEditColor(VX);
                        }
                        else
                        {
                            color1 = getUserEditColor(VZ, 0.6f);
                            color2 = getUserEditColor(VX, 0.6f);
                        }

                        gGL.begin(ManipGL.Mode.TRIANGLES);
                        {
                            gGL.color4fv(color1);
                            gGL.vertex3f(mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), 0f, mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f));
                            gGL.vertex3f(mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.75f), 0f, mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f));
                            gGL.vertex3f(mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f), 0f, mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f));

                            gGL.color4fv(color2);
                            gGL.vertex3f(mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f), 0f, mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f));
                            gGL.vertex3f(mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), 0f, mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.75f));
                            gGL.vertex3f(mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), 0f, mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f));
                        }
                        gGL.end();

                        gGL.LineWidth = 3.0f;
                        gGL.begin(ManipGL.Mode.LINES);
                        {
                            gGL.color4f(0f, 0f, 0f, 0.3f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.1f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.4f);

                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.1f, 0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.25f, 0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.25f);
                            gGL.vertex3f(mPlaneManipOffsetMeters * -PLANE_TICK_SIZE * 0.4f, 0f, mPlaneManipOffsetMeters * PLANE_TICK_SIZE * 0.1f);
                        }
                        gGL.end();
                        gGL.LineWidth = 1.0f;

                        gGL.popMatrix();
                    }

                    if ((mManipPart == EManipPart.LL_NO_PART || mManipPart == EManipPart.LL_XY_PLANE) && LLMathConst.llabs(relative_camera_dir.Z) > MIN_PLANE_MANIP_DOT_PRODUCT)
                    {
                        // render XY plane manipulator
                        gGL.pushMatrix();
                        gGL.scalef(mPlaneManipPositions.X, mPlaneManipPositions.Y, mPlaneManipPositions.Z);

                        LLVector3 v0, v1, v2, v3;
                        gGL.translatef(mPlaneManipOffsetMeters, mPlaneManipOffsetMeters, 0f);
                        v0 = new LLVector3(mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.25f), 0f);
                        v1 = new LLVector3(mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.75f), 0f);
                        v2 = new LLVector3(mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), 0f);
                        v3 = new LLVector3(mPlaneManipOffsetMeters * (-PLANE_TICK_SIZE * 0.75f), mPlaneManipOffsetMeters * (PLANE_TICK_SIZE * 0.25f), 0f);
                        gGL.scalef(mPlaneScales.Z, mPlaneScales.Z, mPlaneScales.Z);
                        if (mHighlightedPart == EManipPart.LL_XY_PLANE)
                        {
                            color1 = getUserEditColor(VX);
                            color2 = getUserEditColor(VY);
                        }
                        else
                        {
                            color1 = getUserEditColor(VX, 0.6f);
                            color2 = getUserEditColor(VY, 0.6f);
                        }

                        gGL.begin(ManipGL.Mode.TRIANGLES);
                        {
                            gGL.color4fv(color1);
                            gGL.vertex3fv(v0);
                            gGL.vertex3fv(v1);
                            gGL.vertex3fv(v2);

                            gGL.color4fv(color2);
                            gGL.vertex3fv(v2);
                            gGL.vertex3fv(v3);
                            gGL.vertex3fv(v0);
                        }
                        gGL.end();

                        gGL.LineWidth = 3.0f;
                        gGL.begin(ManipGL.Mode.LINES);
                        {
                            gGL.color4f(0f, 0f, 0f, 0.3f);
                            LLVector3 v12 = (v1 + v2) * .5f;
                            gGL.vertex3fv(v0);
                            gGL.vertex3fv(v12);
                            gGL.vertex3fv(v12);
                            gGL.vertex3fv(v12 + (v0 - v12) * .3f + (v2 - v12) * .3f);
                            gGL.vertex3fv(v12);
                            gGL.vertex3fv(v12 + (v0 - v12) * .3f + (v1 - v12) * .3f);

                            LLVector3 v23 = (v2 + v3) * .5f;
                            gGL.vertex3fv(v0);
                            gGL.vertex3fv(v23);
                            gGL.vertex3fv(v23);
                            gGL.vertex3fv(v23 + (v0 - v23) * .3f + (v3 - v23) * .3f);
                            gGL.vertex3fv(v23);
                            gGL.vertex3fv(v23 + (v0 - v23) * .3f + (v2 - v23) * .3f);
                        }
                        gGL.end();
                        gGL.LineWidth = 1.0f;

                        gGL.popMatrix();
                    }
                }
                {
                    // Since we draw handles with depth testing off, we need to draw them in the
                    // proper depth order.

                    // Copied from LLDrawable::updateGeometry
                    LLVector3 pos_agent = mObjectSelection.FirstMoveablePosition;
                    LLVector3 camera_agent = mHost.CameraOrigin;
                    LLVector3 headPos = pos_agent - camera_agent;

                    LLVector3 orientWRTHead = headPos * invRotation;

                    // Find nearest vertex
                    int nearest = (orientWRTHead.X < 0.0f ? 1 : 0) +
                        (orientWRTHead.Y < 0.0f ? 2 : 0) +
                        (orientWRTHead.Z < 0.0f ? 4 : 0);

                    // opposite faces on Linden cubes:
                    // 0 & 5
                    // 1 & 3
                    // 2 & 4

                    // Table of order to draw faces, based on nearest vertex
                    for (int i = 0; i < NUM_AXES * 2; i++)
                    {
                        int face = s_face_list[nearest, i];

                        renderArrow(s_which_arrow[face],
                                    mManipPart,
                                    (face >= 3) ? -mConeSize : mConeSize,
                                    (face >= 3) ? -mArrowLengthMeters : mArrowLengthMeters,
                                    mConeSize,
                                    false);
                    }
                }
            }
            gGL.popMatrix();
        }

        private static readonly int[,] s_face_list =
        {
            { 2, 0, 1, 4, 5, 3 }, // v6  F201 F453
            { 2, 0, 3, 4, 5, 1 }, // v7  F203 F451
            { 4, 0, 1, 2, 5, 3 }, // v5  F401 F253
            { 4, 0, 3, 2, 5, 1 }, // v4  F403 F251
            { 2, 5, 1, 4, 0, 3 }, // v2  F251 F403
            { 2, 5, 3, 4, 0, 1 }, // v3  F253 F401
            { 4, 5, 1, 2, 0, 3 }, // v1  F451 F203
            { 4, 5, 3, 2, 0, 1 }, // v0  F453 F201
        };

        private static readonly EManipPart[] s_which_arrow =
        {
            EManipPart.LL_Z_ARROW,
            EManipPart.LL_X_ARROW,
            EManipPart.LL_Y_ARROW,
            EManipPart.LL_X_ARROW,
            EManipPart.LL_Y_ARROW,
            EManipPart.LL_Z_ARROW,
        };

        private void renderArrow(EManipPart which_arrow, EManipPart selected_arrow, float box_size, float arrow_size, float handle_size, bool reverse_direction)
        {
            for (int pass = 1; pass <= 2; pass++)
            {
                using var gls_depth = gGL.DepthTest(true, false, pass == 1 ? ManipDepthFunc.LEqual : ManipDepthFunc.Greater);
                gGL.pushMatrix();

                int index = ARROW_TO_AXIS[(int)which_arrow];

                // assign a color for this arrow
                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                LLColor4 color = getUserEditColor((int)which_arrow - 1);

                if (which_arrow == selected_arrow || which_arrow == mHighlightedPart)
                {
                    if (pass == 2)
                    {
                        color = color * 0.5f;
                        color.A = 1f;
                    }
                }
                else if (selected_arrow != EManipPart.LL_NO_PART)
                {
                    color.A = 0f;
                }
                else
                {
                    color = color * (pass == 1 ? .8f : .35f);
                    color.A = 0.6f;
                }
                // </FS:AR> [FIRE-36909]
                gGL.color4fv(color);

                LLVector3 vec = LLVector3.zero;

                {
                    gGL.LineWidth = 2.0f;
                    gGL.begin(ManipGL.Mode.LINES);
                    SetComponent(ref vec, index, box_size);
                    gGL.vertex3f(vec.X, vec.Y, vec.Z);

                    SetComponent(ref vec, index, arrow_size);
                    gGL.vertex3f(vec.X, vec.Y, vec.Z);
                    gGL.end();
                    gGL.LineWidth = 1.0f;
                }

                gGL.translatef(vec.X, vec.Y, vec.Z);
                gGL.scalef(handle_size, handle_size, handle_size);

                float rot = 0.0f;
                LLVector3 axis = LLVector3.zero;

                switch (which_arrow)
                {
                    case EManipPart.LL_X_ARROW:
                        rot = reverse_direction ? -90.0f : 90.0f;
                        axis.Y = 1.0f;
                        break;
                    case EManipPart.LL_Y_ARROW:
                        rot = reverse_direction ? 90.0f : -90.0f;
                        axis.X = 1.0f;
                        break;
                    case EManipPart.LL_Z_ARROW:
                        rot = reverse_direction ? 180.0f : 0.0f;
                        axis.X = 1.0f;
                        break;
                    default:
                        break;
                }

                gGL.diffuseColor4fv(color);
                gGL.rotatef(rot, axis.X, axis.Y, axis.Z);
                gGL.scalef(Component(mArrowScales, index), Component(mArrowScales, index), Component(mArrowScales, index) * 1.5f);

                gGL.cone();

                gGL.popMatrix();
            }
        }

        private void renderGridVert(float x_trans, float y_trans, float r, float g, float b, float alpha)
        {
            gGL.color4f(r, g, b, alpha);
            switch (mManipPart)
            {
                case EManipPart.LL_YZ_PLANE:
                    gGL.vertex3f(0, x_trans, y_trans);
                    break;
                case EManipPart.LL_XZ_PLANE:
                    gGL.vertex3f(x_trans, 0, y_trans);
                    break;
                case EManipPart.LL_XY_PLANE:
                    gGL.vertex3f(x_trans, y_trans, 0);
                    break;
                default:
                    gGL.vertex3f(0, 0, 0);
                    break;
            }
        }

        public override bool canAffectSelection() => mObjectSelection.CanMove;

        /// <summary>
        /// LLManipTranslate::restoreGL(): the grid texture's mip chain, 512 x 512 down to 1 x 1, as 0xAABBGGRR words
        /// (GL_RGBA bytes read little-endian), row by row.
        /// </summary>
        public static List<uint[]> GridTextureMips()
        {
            var mips = new List<uint[]>();
            uint rez = 512;
            while (rez >= 1)
            {
                uint[] d = new uint[rez * rez];
                for (uint i = 0; i < rez * rez; i++)
                {
                    d[i] = 0x00FFFFFF;
                }

                uint subcol = 0xFFFFFFFF;
                if (rez >= 4)
                {   //large grain grid
                    for (uint i = 0; i < rez; i++)
                    {
                        if (rez <= 16)
                        {
                            if (rez == 16)
                            {
                                subcol = 0xA0FFFFFF;
                            }
                            else if (rez == 8)
                            {
                                subcol = 0x80FFFFFF;
                            }
                            else
                            {
                                subcol = 0x40FFFFFF;
                            }
                        }
                        else
                        {
                            subcol = 0xFFFFFFFF;
                        }
                        d[i * rez + 0] = subcol;
                        d[0 * rez + i] = subcol;
                        if (rez >= 32)
                        {
                            d[i * rez + (rez - 1)] = subcol;
                            d[(rez - 1) * rez + i] = subcol;
                        }

                        if (rez >= 64)
                        {
                            subcol = 0xFFFFFFFF;

                            if (i > 0 && i < (rez - 1))
                            {
                                d[i * rez + 1] = subcol;
                                d[i * rez + (rez - 2)] = subcol;
                                d[1 * rez + i] = subcol;
                                d[(rez - 2) * rez + i] = subcol;
                            }
                        }
                    }
                }

                subcol = 0x50A0A0A0;
                if (rez >= 128)
                { //small grain grid
                    for (uint i = 8; i < rez; i += 8)
                    {
                        for (uint j = 2; j < rez - 2; j++)
                        {
                            d[i * rez + j] = subcol;
                            d[j * rez + i] = subcol;
                        }
                    }
                }
                if (rez >= 64)
                { //medium grain grid
                    if (rez == 64)
                    {
                        subcol = 0x50A0A0A0;
                    }
                    else
                    {
                        subcol = 0xA0D0D0D0;
                    }

                    for (uint i = 32; i < rez; i += 32)
                    {
                        uint pi = i - 1;
                        for (uint j = 2; j < rez - 2; j++)
                        {
                            d[i * rez + j] = subcol;
                            d[j * rez + i] = subcol;

                            if (rez > 128)
                            {
                                d[pi * rez + j] = subcol;
                                d[j * rez + pi] = subcol;
                            }
                        }
                    }
                }
                mips.Add(d);
                rez >>= 1;
            }
            return mips;
        }
    }
}
