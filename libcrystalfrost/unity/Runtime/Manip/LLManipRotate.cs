// libcrystalfrost - the build tools' manipulators, ported from newview/llmaniprotate.cpp (see port/cf_manip_model.h).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
//
// LLManipRotate with the selection's side (saving transforms, drag()'s per-object loops, the updates sent at the end)
// in the library (port/cf_manip_rotate.cpp): handleMouseDownOnPart sends "begin", drag() computes mRotation here and
// sends "rotate" with it, handleMouseUp sends "end". What the rings need of the selection that the base state lacks
// comes in the state's "rotate" extras (can_rotate, the first object's rotations, RotationStep, the agent's up axis).
using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Manip
{
    public sealed class LLManipRotate : LLManip
    {
        private const float RADIUS_PIXELS = 100f;        // size in screen space
        private const float SQ_RADIUS = RADIUS_PIXELS * RADIUS_PIXELS;
        private const float WIDTH_PIXELS = 8;
        private const int CIRCLE_STEPS = 100;
        private const float MAX_MANIP_SELECT_DISTANCE = 100f;
        private const float SNAP_ANGLE_INCREMENT = 5.625f;
        private const float SNAP_ANGLE_DETENTE = SNAP_ANGLE_INCREMENT;
        private const float SNAP_GUIDE_RADIUS_1 = 2.8f;
        private const float SNAP_GUIDE_RADIUS_2 = 2.4f;
        private const float SNAP_GUIDE_RADIUS_3 = 2.2f;
        private const float SNAP_GUIDE_RADIUS_4 = 2.1f;
        private const float SNAP_GUIDE_RADIUS_5 = 2.05f;
        private const float SNAP_GUIDE_INNER_RADIUS = 2f;
        private static readonly float AXIS_ONTO_CAM_TOLERANCE = MathF.Cos(80f * LLMathConst.DEG_TO_RAD);
        private const float SELECTED_MANIPULATOR_SCALE = 1.05f;
        private const float MANIPULATOR_SCALE_HALF_LIFE = 0.07f;

        private static readonly LLVector3 x_axis_neg = new LLVector3(-1f, 0f, 0f);
        private static readonly LLVector3 y_axis_neg = new LLVector3(0f, -1f, 0f);
        private static readonly LLVector3 z_axis_neg = new LLVector3(0f, 0f, -1f);

        /// <summary>mRotationCenter: Firestorm keeps it global; here the agent frame (constant offset over a drag).</summary>
        private LLVector3 mRotationCenter;
        private int mCenterScreenX;
        private int mCenterScreenY;
        private LLQuaternion mRotation = LLQuaternion.DEFAULT;

        private LLVector3 mMouseDown;
        private LLVector3 mMouseCur;
        // mAgentSelfAtAxis: own agent uses separate rotation method; the library saves it at "begin"
        private float mRadiusMeters;

        private LLVector3 mCenterToCam;
        private LLVector3 mCenterToCamNorm;
        private float mCenterToCamMag;
        private LLVector3 mCenterToProfilePlane;
        private float mCenterToProfilePlaneMag;

        private bool mSmoothRotate;
        private bool mCamEdgeOn;

        private LLVector4 mManipulatorScales = new LLVector4(1f, 1f, 1f, 1f);

        /// <summary>LLGLEnable cull_face(GL_CULL_FACE): ManipGL has no culling, so this file culls its own triangles.</summary>
        private bool mCullFace;

        public LLManipRotate(IManipHost host) : base(host)
        {
        }

        public override string ToolName => "rotate";

        // ---- what the library publishes for this manipulator (cf_manip_rotate.cpp rotateState) ----

        private Dictionary<string, object> Extras => mObjectSelection.RotateExtras;

        /// <summary>mObjectSelection->getFirstMoveableObject(true) != NULL.</summary>
        private bool hasFirstMoveableObject() => ManipState.ExtraBool(Extras, "has_first_object");

        /// <summary>mObjectSelection->getFirstMoveableNode(true) != NULL.</summary>
        private bool hasFirstMoveableNode() => ManipState.ExtraBool(Extras, "has_first_node");

        /// <summary>first_object->getRotationEdit().</summary>
        private LLQuaternion firstObjectRotationEdit() => ManipState.ExtraQuaternion(Extras, "first_rotation_edit");

        /// <summary>first_node->mSavedRotation.</summary>
        private LLQuaternion firstNodeSavedRotation() => ManipState.ExtraQuaternion(Extras, "first_saved_rotation");

        /// <summary>first_node->getObject()->getRenderRotation().</summary>
        private LLQuaternion firstNodeRenderRotation() => ManipState.ExtraQuaternion(Extras, "first_render_rotation");

        /// <summary>gAgent.getUpAxis().</summary>
        private LLVector3 agentUpAxis()
        {
            if (Extras != null && Extras.ContainsKey("agent_up_axis"))
            {
                return ManipState.ExtraVector3(Extras, "agent_up_axis");
            }
            return LLVector3.z_axis;
        }

        // ---- llmaniprotate.cpp ----

        // LLManipRotate::render()
        public override void render(ManipGL gl)
        {
            gGL = gl;
            // LLGLSUIDefault gls_ui; white texture; LLGLDepthTest gls_depth(GL_TRUE); LLGLEnable gl_blend(GL_BLEND)
            using var gls_depth_outer = gGL.DepthTest(true);

            // You can rotate if you can move
            if (!hasFirstMoveableObject())
            {
                return;
            }

            if (!updateVisiblity())
            {
                return;
            }

            gGL.matrixModeModelview();
            gGL.pushMatrix();
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                float zoom = mObjectSelection.HudZoom;
                gGL.scalef(zoom, zoom, zoom);
            }

            LLVector3 center = mRotationCenter;

            float width_meters = WIDTH_PIXELS * mRadiusMeters / RADIUS_PIXELS;

            gGL.pushMatrix();
            {
                // are we in the middle of a constrained drag?
                if (mManipPart >= EManipPart.LL_ROT_X && mManipPart <= EManipPart.LL_ROT_Z)
                {
                    renderSnapGuides();
                }
                else
                {
                    // gDebugProgram.bind();

                    bool old_cull = mCullFace;
                    mCullFace = true;   // LLGLEnable cull_face(GL_CULL_FACE);
                    using (gGL.DepthTest(false))
                    {
                        gGL.pushMatrix();
                        {
                            // Draw "sphere" (intersection of sphere with tangent cone that has apex at camera)
                            gGL.translatef(mCenterToProfilePlane.X, mCenterToProfilePlane.Y, mCenterToProfilePlane.Z);
                            gGL.translatef(center.X, center.Y, center.Z);

                            // Inverse change of basis vectors
                            LLVector3 forward = mCenterToCamNorm;
                            LLVector3 left = LLVector3.Cross(agentUpAxis(), forward);
                            left.normVec();
                            LLVector3 up = LLVector3.Cross(forward, left);

                            // mat.initRows(a, b, c, (0, 0, 0, 1)); gGL.multMatrix(mat): a pure rotation
                            gGL.rotate(LLQuaternion.FromAxes(-forward, up, left));

                            gGL.rotatef(-90, 0f, 1f, 0f);
                            LLColor4 color = default;
                            if (mManipPart == EManipPart.LL_ROT_ROLL || mHighlightedPart == EManipPart.LL_ROT_ROLL)
                            {
                                color.setVec(0.8f, 0.8f, 0.8f, 0.8f);
                                gGL.scalef(mManipulatorScales.W, mManipulatorScales.W, mManipulatorScales.W);
                            }
                            else
                            {
                                color.setVec(0.7f, 0.7f, 0.7f, 0.6f);
                            }
                            gGL.diffuseColor4fv(color);
                            gl_washer_2d(mRadiusMeters + width_meters, mRadiusMeters, CIRCLE_STEPS, color, color);

                            if (mManipPart == EManipPart.LL_NO_PART)
                            {
                                setColor(new LLColor4(0.7f, 0.7f, 0.7f, 0.3f));
                                gl_circle_2d(0, 0, mRadiusMeters, CIRCLE_STEPS, true);
                            }
                        }
                        gGL.popMatrix();
                    }
                    mCullFace = old_cull;

                    // gUIProgram.bind();
                }

                gGL.translatef(center.X, center.Y, center.Z);

                LLQuaternion grid_rotation = mObjectSelection.GridRotation;

                gGL.rotate(grid_rotation);

                // gDebugProgram.bind();

                float interpolant = Smooth.getInterpolant(MANIPULATOR_SCALE_HALF_LIFE);

                if (mManipPart == EManipPart.LL_ROT_Z)
                {
                    mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, 1f, SELECTED_MANIPULATOR_SCALE, 1f), interpolant);
                    gGL.pushMatrix();
                    {
                        // selected part
                        gGL.scalef(mManipulatorScales.Z, mManipulatorScales.Z, mManipulatorScales.Z);
                        // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                        //renderActiveRing( mRadiusMeters, width_meters, LLColor4( 0.f, 0.f, 1.f, 1.f) , LLColor4( 0.f, 0.f, 1.f, 0.3f ));
                        renderActiveRing(mRadiusMeters, width_meters, getUserEditColor(VZ), getUserEditColor(VZ, 0.3f));
                        // </FS:AR> [FIRE-36909]
                    }
                    gGL.popMatrix();
                }
                else if (mManipPart == EManipPart.LL_ROT_Y)
                {
                    mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, SELECTED_MANIPULATOR_SCALE, 1f, 1f), interpolant);
                    gGL.pushMatrix();
                    {
                        gGL.rotatef(90f, 1f, 0f, 0f);
                        gGL.scalef(mManipulatorScales.Y, mManipulatorScales.Y, mManipulatorScales.Y);
                        // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                        //renderActiveRing( mRadiusMeters, width_meters, LLColor4( 0.f, 1.f, 0.f, 1.f), LLColor4( 0.f, 1.f, 0.f, 0.3f));
                        renderActiveRing(mRadiusMeters, width_meters, getUserEditColor(VY), getUserEditColor(VY, 0.3f));
                        // </FS:AR> [FIRE-36909]
                    }
                    gGL.popMatrix();
                }
                else if (mManipPart == EManipPart.LL_ROT_X)
                {
                    mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(SELECTED_MANIPULATOR_SCALE, 1f, 1f, 1f), interpolant);
                    gGL.pushMatrix();
                    {
                        gGL.rotatef(90f, 0f, 1f, 0f);
                        gGL.scalef(mManipulatorScales.X, mManipulatorScales.X, mManipulatorScales.X);
                        // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                        //renderActiveRing( mRadiusMeters, width_meters, LLColor4( 1.f, 0.f, 0.f, 1.f), LLColor4( 1.f, 0.f, 0.f, 0.3f));
                        renderActiveRing(mRadiusMeters, width_meters, getUserEditColor(VX), getUserEditColor(VX, 0.3f));
                        // </FS:AR> [FIRE-36909]
                    }
                    gGL.popMatrix();
                }
                else if (mManipPart == EManipPart.LL_ROT_ROLL)
                {
                    mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, 1f, 1f, SELECTED_MANIPULATOR_SCALE), interpolant);
                }
                else if (mManipPart == EManipPart.LL_NO_PART)
                {
                    if (mHighlightedPart == EManipPart.LL_NO_PART)
                    {
                        mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, 1f, 1f, 1f), interpolant);
                    }

                    bool old_cull = mCullFace;
                    mCullFace = true;   // LLGLEnable cull_face(GL_CULL_FACE);
                    using var gls_depth = gGL.DepthTest(false);
                    //LLGLDisable gls_stencil(GL_STENCIL_TEST);

                    // First pass: centers. Second pass: sides.
                    for (int i = 0; i < 2; i++)
                    {
                        gGL.pushMatrix();
                        {
                            if (mHighlightedPart == EManipPart.LL_ROT_Z)
                            {
                                mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, 1f, SELECTED_MANIPULATOR_SCALE, 1f), interpolant);
                                gGL.scalef(mManipulatorScales.Z, mManipulatorScales.Z, mManipulatorScales.Z);
                                // hovering over part
                                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                                //gl_ring( mRadiusMeters, width_meters, LLColor4( 0.f, 0.f, 1.f, 1.f ), LLColor4( 0.f, 0.f, 1.f, 0.5f ), CIRCLE_STEPS, i);
                                gl_ring(mRadiusMeters, width_meters, getUserEditColor(VZ), getUserEditColor(VZ, 0.5f), CIRCLE_STEPS, i != 0);
                                // </FS:AR> [FIRE-36909]
                            }
                            else
                            {
                                // default
                                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                                //gl_ring( mRadiusMeters, width_meters, LLColor4( 0.f, 0.f, 0.8f, 0.8f ), LLColor4( 0.f, 0.f, 0.8f, 0.4f ), CIRCLE_STEPS, i);
                                gl_ring(mRadiusMeters, width_meters, getUserEditColor(VZ, 0.8f), getUserEditColor(VZ, 0.4f), CIRCLE_STEPS, i != 0);
                                // </FS:AR> [FIRE-36909]
                            }
                        }
                        gGL.popMatrix();

                        gGL.pushMatrix();
                        {
                            gGL.rotatef(90f, 1f, 0f, 0f);
                            if (mHighlightedPart == EManipPart.LL_ROT_Y)
                            {
                                mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, SELECTED_MANIPULATOR_SCALE, 1f, 1f), interpolant);
                                gGL.scalef(mManipulatorScales.Y, mManipulatorScales.Y, mManipulatorScales.Y);
                                // hovering over part
                                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                                //gl_ring( mRadiusMeters, width_meters, LLColor4( 0.f, 1.f, 0.f, 1.f ), LLColor4( 0.f, 1.f, 0.f, 0.5f ), CIRCLE_STEPS, i);
                                gl_ring(mRadiusMeters, width_meters, getUserEditColor(VY), getUserEditColor(VY, 0.5f), CIRCLE_STEPS, i != 0);
                                // </FS:AR> [FIRE-36909]
                            }
                            else
                            {
                                // default
                                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                                //gl_ring( mRadiusMeters, width_meters, LLColor4( 0.f, 0.8f, 0.f, 0.8f ), LLColor4( 0.f, 0.8f, 0.f, 0.4f ), CIRCLE_STEPS, i);
                                gl_ring(mRadiusMeters, width_meters, getUserEditColor(VY, 0.8f), getUserEditColor(VY, 0.4f), CIRCLE_STEPS, i != 0);
                                // </FS:AR> [FIRE-36909]
                            }
                        }
                        gGL.popMatrix();

                        gGL.pushMatrix();
                        {
                            gGL.rotatef(90f, 0f, 1f, 0f);
                            if (mHighlightedPart == EManipPart.LL_ROT_X)
                            {
                                mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(SELECTED_MANIPULATOR_SCALE, 1f, 1f, 1f), interpolant);
                                gGL.scalef(mManipulatorScales.X, mManipulatorScales.X, mManipulatorScales.X);

                                // hovering over part
                                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                                //gl_ring( mRadiusMeters, width_meters, LLColor4( 1.f, 0.f, 0.f, 1.f ), LLColor4( 1.f, 0.f, 0.f, 0.5f ), CIRCLE_STEPS, i);
                                gl_ring(mRadiusMeters, width_meters, getUserEditColor(VX), getUserEditColor(VX, 0.5f), CIRCLE_STEPS, i != 0);
                                // </FS:AR> [FIRE-36909]
                            }
                            else
                            {
                                // default
                                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                                //gl_ring( mRadiusMeters, width_meters, LLColor4( 0.8f, 0.f, 0.f, 0.8f ), LLColor4( 0.8f, 0.f, 0.f, 0.4f ), CIRCLE_STEPS, i);
                                gl_ring(mRadiusMeters, width_meters, getUserEditColor(VX), getUserEditColor(VX, 0.4f), CIRCLE_STEPS, i != 0);
                                // </FS:AR> [FIRE-36909]
                            }
                        }
                        gGL.popMatrix();

                        if (mHighlightedPart == EManipPart.LL_ROT_ROLL)
                        {
                            mManipulatorScales = lerp4(mManipulatorScales, new LLVector4(1f, 1f, 1f, SELECTED_MANIPULATOR_SCALE), interpolant);
                        }
                    }
                    mCullFace = old_cull;
                }

                // gUIProgram.bind();
            }
            gGL.popMatrix();
            gGL.popMatrix();

            LLQuaternion object_rot = firstObjectRotationEdit();
            object_rot.getEulerAngles(out float ex, out float ey, out float ez);
            LLVector3 euler_angles = new LLVector3(ex, ey, ez);
            euler_angles = euler_angles * LLMathConst.RAD_TO_DEG;
            euler_angles.X = ll_round((euler_angles.X + 360f) % 360f, 0.05f);
            euler_angles.Y = ll_round((euler_angles.Y + 360f) % 360f, 0.05f);
            euler_angles.Z = ll_round((euler_angles.Z + 360f) % 360f, 0.05f);

            renderXYZ(euler_angles);
        }

        // LLManipRotate::handleMouseDown()
        public override bool handleMouseDown(int x, int y, int mask)
        {
            bool handled = false;

            if (hasFirstMoveableObject())
            {
                if (mHighlightedPart != EManipPart.LL_NO_PART)
                {
                    handled = handleMouseDownOnPart(x, y, mask);
                }
            }

            return handled;
        }

        // Assumes that one of the parts of the manipulator was hit.
        // LLManipRotate::handleMouseDownOnPart()
        public override bool handleMouseDownOnPart(int x, int y, int mask)
        {
            bool can_rotate = canAffectSelection();
            if (!can_rotate)
            {
                return false;
            }

            highlightManipulators(x, y);
            EManipPart hit_part = mHighlightedPart;
            // we just started a drag, so save initial object positions
            // (the library: saveSelectedObjectTransform(SELECT_ACTION_TYPE_ROTATE), enableSilhouette(false), and
            // mAgentSelfAtAxis = gAgent.getAtAxis())

            // save selection center
            mRotationCenter = getPivotPoint(); //LLSelectMgr::getInstance()->getSelectionCenterGlobal();

            mManipPart = hit_part;
            LLVector3 center = mRotationCenter;

            if (mManipPart == EManipPart.LL_ROT_GENERAL)
            {
                mMouseDown = intersectMouseWithSphere(x, y, center, mRadiusMeters);
            }
            else
            {
                // Project onto the plane of the ring
                LLVector3 axis = getConstraintAxis();

                float axis_onto_cam = LLMathConst.llabs(LLVector3.Dot(axis, mCenterToCamNorm));
                float AXIS_ONTO_CAM_TOL = MathF.Cos(85f * LLMathConst.DEG_TO_RAD);
                if (axis_onto_cam < AXIS_ONTO_CAM_TOL)
                {
                    LLVector3 up_from_axis = LLVector3.Cross(mCenterToCamNorm, axis);
                    up_from_axis.normVec();
                    getMousePointOnPlaneAgent(out LLVector3 cur_intersection, x, y, center, mCenterToCam);
                    cur_intersection -= center;
                    mMouseDown = LLVector3.projected_vec(cur_intersection, up_from_axis);
                    float mouse_depth = SNAP_GUIDE_INNER_RADIUS * mRadiusMeters;
                    float mouse_dist_sqrd = mMouseDown.magVecSquared();
                    if (mouse_dist_sqrd > 0.0001f)
                    {
                        mouse_depth = MathF.Sqrt((SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) * (SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) -
                                            mouse_dist_sqrd);
                    }
                    LLVector3 projected_center_to_cam = mCenterToCamNorm - LLVector3.projected_vec(mCenterToCamNorm, axis);
                    mMouseDown += mouse_depth * projected_center_to_cam;
                }
                else
                {
                    mMouseDown = findNearestPointOnRing(x, y, center, axis) - center;
                    mMouseDown.normVec();
                }
            }

            mMouseCur = mMouseDown;

            mHost.Send(ToolName, "begin", ("part", (int)hit_part), ("center", mRotationCenter));

            // Route future Mouse messages here preemptively.  (Release on mouse up.)
            setMouseCapture(true);

            mHelpTextTimerStart = mHost.Now;
            sNumTimesHelpTextShown++;
            return true;
        }

        // LLManipRotate::findNearestPointOnRing()
        private LLVector3 findNearestPointOnRing(int x, int y, LLVector3 center, LLVector3 axis)
        {
            // Project the delta onto the ring and rescale it by the radius so that it's _on_ the ring.
            getMousePointOnPlaneAgent(out LLVector3 proj_onto_ring, x, y, center, axis);
            proj_onto_ring -= center;
            proj_onto_ring.normVec();

            return center + proj_onto_ring * mRadiusMeters;
        }

        // LLManipRotate::handleMouseUp()
        public override bool handleMouseUp(int x, int y, int mask)
        {
            // first, perform normal processing in case this was a quick-click
            handleHover(x, y, mask);

            if (hasMouseCapture())
            {
                mManipPart = EManipPart.LL_NO_PART;

                // the library: clears mUnselectedChildrenPositions, sendMultipleUpdate(UPD_ROTATION | UPD_POSITION),
                // enableSilhouette(true), updateSelectionCenter(), saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK)
                mHost.Send(ToolName, "end");
            }

            setMouseCapture(false);       // LLManip::handleMouseUp
            return true;
        }

        // LLManipRotate::handleHover()
        public override bool handleHover(int x, int y, int mask)
        {
            if (hasMouseCapture())
            {
                if (mObjectSelection.IsEmpty)
                {
                    // Somehow the object got deselected while we were dragging it.
                    setMouseCapture(false);
                }
                else
                {
                    drag(x, y);
                }
            }
            else
            {
                highlightManipulators(x, y);
            }

            // gViewerWindow->setCursor(UI_CURSOR_TOOLROTATE): the renderer's
            return true;
        }

        // LLManipRotate::projectToSphere()
        private LLVector3 projectToSphere(float x, float y, out bool on_sphere)
        {
            float z = 0f;
            float dist_squared = x * x + y * y;

            on_sphere = dist_squared <= SQ_RADIUS;
            if (on_sphere)
            {
                z = MathF.Sqrt(SQ_RADIUS - dist_squared);
            }
            return new LLVector3(x, y, z);
        }

        // Freeform rotation
        // LLManipRotate::drag(): mRotation here; the per-object loops in the library ("rotate")
        private void drag(int x, int y)
        {
            if (!updateVisiblity())
            {
                return;
            }

            if (mManipPart == EManipPart.LL_ROT_GENERAL)
            {
                mRotation = dragUnconstrained(x, y);
            }
            else
            {
                mRotation = dragConstrained(x, y);
            }

            bool damped = mSmoothRotate;
            mSmoothRotate = false;

            mHost.Send(ToolName, "rotate", ("rotation", mRotation), ("center", mRotationCenter), ("damped", damped));
        }

        // LLManipRotate::renderActiveRing()
        private void renderActiveRing(float radius, float width, LLColor4 front_color, LLColor4 back_color)
        {
            bool old_cull = mCullFace;
            mCullFace = true;   // LLGLEnable cull_face(GL_CULL_FACE);
            {
                gl_ring(radius, width, back_color, back_color * 0.5f, CIRCLE_STEPS, false);
                gl_ring(radius, width, back_color, back_color * 0.5f, CIRCLE_STEPS, true);
            }
            using (gGL.DepthTest(false))
            {
                gl_ring(radius, width, front_color, front_color * 0.5f, CIRCLE_STEPS, false);
                gl_ring(radius, width, front_color, front_color * 0.5f, CIRCLE_STEPS, true);
            }
            mCullFace = old_cull;
        }

        // LLManipRotate::renderSnapGuides()
        private void renderSnapGuides()
        {
            if (!mObjectSelection.GetBOOL("SnapEnabled", true))
            {
                return;
            }

            LLQuaternion grid_rotation = mObjectSelection.SnapGridRotation;

            LLVector3 constraint_axis = getConstraintAxis();

            LLVector3 center = mRotationCenter;
            LLVector3 cam_at_axis;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                cam_at_axis = new LLVector3(1f, 0f, 0f);
            }
            else
            {
                cam_at_axis = center - mHost.CameraOrigin;
                cam_at_axis.normVec();
            }

            LLVector3 world_snap_axis;
            LLVector3 test_axis = constraint_axis;

            bool constrain_to_ref_object = false;
            // isAgentAvatarValid(): the renderer only has an attachment selection with a valid avatar
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_ATTACHMENT)
            {
                test_axis = test_axis * ~grid_rotation;
            }
            else if (mObjectSelection.GridMode == EGridMode.GRID_MODE_REF_OBJECT)
            {
                test_axis = test_axis * ~grid_rotation;
                constrain_to_ref_object = true;
            }

            test_axis.abs();

            // find closest global/reference axis to local constraint axis;
            if (test_axis.X > test_axis.Y && test_axis.X > test_axis.Z)
            {
                world_snap_axis = LLVector3.y_axis;
            }
            else if (test_axis.Y > test_axis.Z)
            {
                world_snap_axis = LLVector3.z_axis;
            }
            else
            {
                world_snap_axis = LLVector3.x_axis;
            }

            LLVector3 projected_snap_axis = world_snap_axis;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_ATTACHMENT)
            {
                projected_snap_axis = projected_snap_axis * grid_rotation;
            }
            else if (constrain_to_ref_object)
            {
                projected_snap_axis = projected_snap_axis * grid_rotation;
            }

            // project world snap axis onto constraint plane
            projected_snap_axis -= LLVector3.projected_vec(projected_snap_axis, constraint_axis);
            projected_snap_axis.normVec();

            bool is_attachment = mObjectSelection.IsAttachment;
            LLColor4 white = LLColor4.white;

            int num_rings = mCamEdgeOn ? 2 : 1;
            for (int ring_num = 0; ring_num < num_rings; ring_num++)
            {
                center = mRotationCenter;

                if (mCamEdgeOn)
                {
                    // draw two opposing rings
                    if (ring_num == 0)
                    {
                        center += constraint_axis * mRadiusMeters * 0.5f;
                    }
                    else
                    {
                        center -= constraint_axis * mRadiusMeters * 0.5f;
                    }
                }

                using var gls_depth = gGL.DepthTest(false);
                for (int pass = 0; pass < 3; pass++)
                {
                    // render snap guide ring
                    gGL.pushMatrix();

                    LLQuaternion snap_guide_rot = LLQuaternion.shortestArc(LLVector3.z_axis, getConstraintAxis());
                    gGL.translatef(center.X, center.Y, center.Z);
                    gGL.rotate(snap_guide_rot);

                    LLColor4 line_color = setupSnapGuideRenderPass(pass);

                    gGL.color4fv(line_color);

                    if (mCamEdgeOn)
                    {
                        // render an arc
                        LLVector3 edge_normal = LLVector3.Cross(cam_at_axis, constraint_axis);
                        edge_normal.normVec();
                        LLVector3 x_axis_snap = LLVector3.x_axis * snap_guide_rot;
                        LLVector3 y_axis_snap = LLVector3.y_axis * snap_guide_rot;

                        float end_angle = MathF.Atan2(LLVector3.Dot(y_axis_snap, edge_normal), LLVector3.Dot(x_axis_snap, edge_normal));
                        //F32 start_angle = angle_between((-1.f * LLVector3::x_axis) * snap_guide_rot, edge_normal);
                        float start_angle = end_angle - LLMathConst.F_PI;
                        gl_arc_2d(0f, 0f, mRadiusMeters * SNAP_GUIDE_INNER_RADIUS, CIRCLE_STEPS, false, start_angle, end_angle);
                    }
                    else
                    {
                        gl_circle_2d(0f, 0f, mRadiusMeters * SNAP_GUIDE_INNER_RADIUS, CIRCLE_STEPS, false);
                    }
                    gGL.popMatrix();

                    for (int i = 0; i < 64; i++)
                    {
                        bool render_text = true;
                        float deg = 5.625f * (float)i;
                        LLVector3 inner_point;
                        LLVector3 outer_point;
                        LLVector3 text_point;
                        LLQuaternion rot = LLQuaternion.AngleAxis(deg * LLMathConst.DEG_TO_RAD, constraint_axis);
                        gGL.begin(ManipGL.Mode.LINES);
                        {
                            inner_point = (projected_snap_axis * mRadiusMeters * SNAP_GUIDE_INNER_RADIUS * rot) + center;
                            float tick_length = 0f;
                            if (i % 16 == 0)
                            {
                                tick_length = mRadiusMeters * (SNAP_GUIDE_RADIUS_1 - SNAP_GUIDE_INNER_RADIUS);
                            }
                            else if (i % 8 == 0)
                            {
                                tick_length = mRadiusMeters * (SNAP_GUIDE_RADIUS_2 - SNAP_GUIDE_INNER_RADIUS);
                            }
                            else if (i % 4 == 0)
                            {
                                tick_length = mRadiusMeters * (SNAP_GUIDE_RADIUS_3 - SNAP_GUIDE_INNER_RADIUS);
                            }
                            else if (i % 2 == 0)
                            {
                                tick_length = mRadiusMeters * (SNAP_GUIDE_RADIUS_4 - SNAP_GUIDE_INNER_RADIUS);
                            }
                            else
                            {
                                tick_length = mRadiusMeters * (SNAP_GUIDE_RADIUS_5 - SNAP_GUIDE_INNER_RADIUS);
                            }

                            if (mCamEdgeOn)
                            {
                                // don't draw ticks that are on back side of circle
                                float dot = LLVector3.Dot(cam_at_axis, projected_snap_axis * rot);
                                if (dot > 0f)
                                {
                                    outer_point = inner_point;
                                    render_text = false;
                                }
                                else
                                {
                                    if (ring_num == 0)
                                    {
                                        outer_point = inner_point + (constraint_axis * tick_length) * rot;
                                    }
                                    else
                                    {
                                        outer_point = inner_point - (constraint_axis * tick_length) * rot;
                                    }
                                }
                            }
                            else
                            {
                                outer_point = inner_point + (projected_snap_axis * tick_length) * rot;
                            }

                            text_point = outer_point + (projected_snap_axis * mRadiusMeters * 0.1f) * rot;

                            gGL.vertex3fv(inner_point);
                            gGL.vertex3fv(outer_point);
                        }
                        gGL.end();

                        //RN: text rendering does own shadow pass, so only render once
                        if (pass == 1 && render_text && i % 16 == 0)
                        {
                            if (world_snap_axis.X != 0f)
                            {
                                if (i == 0)
                                {
                                    renderTickText(text_point, is_attachment ? str("Direction_Forward") : str("Direction_East"), white);
                                }
                                else if (i == 16)
                                {
                                    if (constraint_axis.Z > 0f)
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Left") : str("Direction_North"), white);
                                    }
                                    else
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Right") : str("Direction_South"), white);
                                    }
                                }
                                else if (i == 32)
                                {
                                    renderTickText(text_point, is_attachment ? str("Direction_Back") : str("Direction_West"), white);
                                }
                                else
                                {
                                    if (constraint_axis.Z > 0f)
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Right") : str("Direction_South"), white);
                                    }
                                    else
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Left") : str("Direction_North"), white);
                                    }
                                }
                            }
                            else if (world_snap_axis.Y != 0f)
                            {
                                if (i == 0)
                                {
                                    renderTickText(text_point, is_attachment ? str("Direction_Left") : str("Direction_North"), white);
                                }
                                else if (i == 16)
                                {
                                    if (constraint_axis.X > 0f)
                                    {
                                        renderTickText(text_point, str("Direction_Up"), white);
                                    }
                                    else
                                    {
                                        renderTickText(text_point, str("Direction_Down"), white);
                                    }
                                }
                                else if (i == 32)
                                {
                                    renderTickText(text_point, is_attachment ? str("Direction_Right") : str("Direction_South"), white);
                                }
                                else
                                {
                                    if (constraint_axis.X > 0f)
                                    {
                                        renderTickText(text_point, str("Direction_Down"), white);
                                    }
                                    else
                                    {
                                        renderTickText(text_point, str("Direction_Up"), white);
                                    }
                                }
                            }
                            else if (world_snap_axis.Z != 0f)
                            {
                                if (i == 0)
                                {
                                    renderTickText(text_point, str("Direction_Up"), white);
                                }
                                else if (i == 16)
                                {
                                    if (constraint_axis.Y > 0f)
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Forward") : str("Direction_East"), white);
                                    }
                                    else
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Back") : str("Direction_West"), white);
                                    }
                                }
                                else if (i == 32)
                                {
                                    renderTickText(text_point, str("Direction_Down"), white);
                                }
                                else
                                {
                                    if (constraint_axis.Y > 0f)
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Back") : str("Direction_West"), white);
                                    }
                                    else
                                    {
                                        renderTickText(text_point, is_attachment ? str("Direction_Forward") : str("Direction_East"), white);
                                    }
                                }
                            }
                        }
                        gGL.color4fv(line_color);
                    }

                    // now render projected object axis
                    if (mInSnapRegime)
                    {
                        getObjectAxisClosestToMouse(out LLVector3 object_axis);

                        // project onto constraint plane
                        object_axis = object_axis * firstNodeRenderRotation();
                        object_axis = object_axis - (LLVector3.Dot(object_axis, getConstraintAxis())) * getConstraintAxis();
                        object_axis.normVec();
                        object_axis = object_axis * SNAP_GUIDE_INNER_RADIUS * mRadiusMeters + center;
                        LLVector3 line_start = center;

                        gGL.begin(ManipGL.Mode.LINES);
                        {
                            gGL.vertex3fv(line_start);
                            gGL.vertex3fv(object_axis);
                        }
                        gGL.end();

                        // draw snap guide arrow
                        gGL.begin(ManipGL.Mode.TRIANGLES);
                        {
                            LLVector3 arrow_dir;
                            LLVector3 arrow_span = LLVector3.Cross(object_axis - line_start, getConstraintAxis());
                            arrow_span.normVec();

                            arrow_dir = mCamEdgeOn ? getConstraintAxis() : object_axis - line_start;
                            arrow_dir.normVec();
                            if (ring_num == 1)
                            {
                                arrow_dir = arrow_dir * -1f;
                            }
                            gGL.vertex3fv(object_axis + arrow_dir * mRadiusMeters * 0.1f);
                            gGL.vertex3fv(object_axis + arrow_span * mRadiusMeters * 0.1f);
                            gGL.vertex3fv(object_axis - arrow_span * mRadiusMeters * 0.1f);
                        }
                        gGL.end();

                        using (gGL.DepthTest(true))
                        {
                            gGL.begin(ManipGL.Mode.LINES);
                            {
                                gGL.vertex3fv(line_start);
                                gGL.vertex3fv(object_axis);
                            }
                            gGL.end();

                            // draw snap guide arrow
                            gGL.begin(ManipGL.Mode.TRIANGLES);
                            {
                                LLVector3 arrow_dir;
                                LLVector3 arrow_span = LLVector3.Cross(object_axis - line_start, getConstraintAxis());
                                arrow_span.normVec();

                                arrow_dir = mCamEdgeOn ? getConstraintAxis() : object_axis - line_start;
                                arrow_dir.normVec();
                                if (ring_num == 1)
                                {
                                    arrow_dir = arrow_dir * -1f;
                                }

                                gGL.vertex3fv(object_axis + arrow_dir * mRadiusMeters * 0.1f);
                                gGL.vertex3fv(object_axis + arrow_span * mRadiusMeters * 0.1f);
                                gGL.vertex3fv(object_axis - arrow_span * mRadiusMeters * 0.1f);
                            }
                            gGL.end();
                        }
                    }
                }
            }
            gGL.ShadowViewport = false;
            gGL.LineWidth = 1f;

            // render help text
            if (mObjectSelection.SelectType != ESelectType.SELECT_TYPE_HUD)
            {
                if (helpTextElapsed() < sHelpTextVisibleTime + sHelpTextFadeTime && sNumTimesHelpTextShown < sMaxTimesShowHelpText)
                {
                    LLVector3 selection_center_start = mObjectSelection.SavedBBox.getCenterAgent();

                    LLVector3 offset_dir = mHost.CameraUpAxis;

                    float line_alpha = mObjectSelection.GetF32("GridOpacity", 0.7f);

                    LLVector3 help_text_pos = selection_center_start + (mRadiusMeters * 3f * offset_dir);

                    string help_text = str("manip_hint1");
                    LLColor4 help_text_color = LLColor4.white;
                    help_text_color.A = LLMathConst.clamp_rescale(helpTextElapsed(), sHelpTextVisibleTime, sHelpTextVisibleTime + sHelpTextFadeTime, line_alpha, 0f);
                    // x offset -0.5 * width: centred
                    gGL.hudText(help_text, help_text_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, help_text_color, false);
                    help_text = str("manip_hint2");
                    help_text_pos -= offset_dir * mRadiusMeters * 0.4f;
                    gGL.hudText(help_text, help_text_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, help_text_color, false);
                }
            }
        }

        // Returns true if center of sphere is visible.  Also sets a bunch of member variables that are used later (e.g. mCenterToCam)
        // LLManipRotate::updateVisiblity()
        private bool updateVisiblity()
        {
            // Don't want to recalculate the center of the selection during a drag.
            // Due to packet delays, sometimes half the objects in the selection have their
            // new position and half have their old one.  This creates subtle errors in the
            // computed center position for that frame.  Unfortunately, these errors
            // accumulate.  The result is objects seem to "fly apart" during rotations.
            // JC - 03.26.2002
            if (!hasMouseCapture())
            {
                mRotationCenter = getPivotPoint();//LLSelectMgr::getInstance()->getSelectionCenterGlobal();
            }

            bool visible = false;

            //Assume that UI scale factor is equivalent for X and Y axis
            float ui_scale_factor = mHost.UiScale;

            LLVector3 center = mRotationCenter;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                mCenterToCam = new LLVector3(-1f / mObjectSelection.HudZoom, 0f, 0f);
                mCenterToCamNorm = mCenterToCam;
                mCenterToCamMag = mCenterToCamNorm.normVec();

                mRadiusMeters = RADIUS_PIXELS / (float)mHost.ViewHeightInPixels;
                mRadiusMeters /= mObjectSelection.HudZoom;
                mRadiusMeters *= ui_scale_factor;
                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                mRadiusMeters *= getUserEditHandleScaling();
                // </FS:AR> [FIRE-36909]

                mCenterToProfilePlaneMag = mRadiusMeters * mRadiusMeters / mCenterToCamMag;
                mCenterToProfilePlane = -mCenterToProfilePlaneMag * mCenterToCamNorm;

                // x axis range is (-aspect * 0.5f, +aspect * 0.5)
                // y axis range is (-0.5, 0.5)
                // so use getWorldViewHeightRaw as scale factor when converting to pixel coordinates
                mCenterScreenX = (int)((0.5f - center.Y) / mObjectSelection.HudZoom * mHost.WorldViewHeightScaled);
                mCenterScreenY = (int)((center.Z + 0.5f) / mObjectSelection.HudZoom * mHost.WorldViewHeightScaled);
                visible = true;
            }
            else
            {
                visible = mHost.ProjectPosAgentToScreen(center, out mCenterScreenX, out mCenterScreenY);
                if (visible)
                {
                    mCenterToCam = mHost.CameraOrigin - center;
                    mCenterToCamNorm = mCenterToCam;
                    mCenterToCamMag = mCenterToCamNorm.normVec();
                    LLVector3 cameraAtAxis = mHost.CameraAtAxis;
                    cameraAtAxis.normVec();

                    float z_dist = -1f * LLVector3.Dot(mCenterToCam, cameraAtAxis);

                    // Don't drag manip if object too far away
                    // (LimitSelectDistance: max_select is MaxSelectDistance, or -1 when off)
                    if (mObjectSelection.MaxSelect >= 0f)
                    {
                        float max_select_distance = mObjectSelection.MaxSelect;
                        if (LLVector3.dist_vec_squared(mObjectSelection.AgentPosition, center) > (max_select_distance * max_select_distance))
                        {
                            visible = false;
                        }
                    }

                    if (mCenterToCamMag > 0.001f)
                    {
                        float fraction_of_fov = RADIUS_PIXELS / (float)mHost.ViewHeightInPixels;
                        float apparent_angle = fraction_of_fov * mHost.CameraView;  // radians
                        mRadiusMeters = z_dist * MathF.Tan(apparent_angle);
                        mRadiusMeters *= ui_scale_factor;
                        // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                        mRadiusMeters *= getUserEditHandleScaling();
                        // </FS:AR> [FIRE-36909]

                        mCenterToProfilePlaneMag = mRadiusMeters * mRadiusMeters / mCenterToCamMag;
                        mCenterToProfilePlane = -mCenterToProfilePlaneMag * mCenterToCamNorm;
                    }
                    else
                    {
                        visible = false;
                    }
                }
            }

            mCamEdgeOn = false;
            float axis_onto_cam = mManipPart >= EManipPart.LL_ROT_X ? LLMathConst.llabs(LLVector3.Dot(getConstraintAxis(), mCenterToCamNorm)) : 0f;
            if (axis_onto_cam < AXIS_ONTO_CAM_TOLERANCE)
            {
                mCamEdgeOn = true;
            }

            return visible;
        }

        // LLManipRotate::dragUnconstrained()
        private LLQuaternion dragUnconstrained(int x, int y)
        {
            LLVector3 cam = mHost.CameraOrigin;
            LLVector3 center = mRotationCenter;

            mMouseCur = intersectMouseWithSphere(x, y, center, mRadiusMeters);

            float delta_x = (float)(mCenterScreenX - x);
            float delta_y = (float)(mCenterScreenY - y);

            float dist_from_sphere_center = MathF.Sqrt(delta_x * delta_x + delta_y * delta_y);

            LLVector3 axis = LLVector3.Cross(mMouseDown, mMouseCur);
            float angle = MathF.Atan2(MathF.Sqrt(LLVector3.Dot(axis, axis)), LLVector3.Dot(mMouseDown, mMouseCur));
            axis.normVec();
            LLQuaternion sphere_rot = LLQuaternion.AngleAxis(angle, axis);

            if (is_approx_zero(1f - LLVector3.Dot(mMouseDown, mMouseCur)))
            {
                return LLQuaternion.DEFAULT;
            }
            // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
            // else if (dist_from_sphere_center < RADIUS_PIXELS)
            else if (dist_from_sphere_center < RADIUS_PIXELS * getUserEditHandleScaling())
            // </FS:AR> [FIRE-36909]
            {
                return sphere_rot;
            }
            else
            {
                getMousePointOnPlaneAgent(out LLVector3 intersection, x, y, center + mCenterToProfilePlane, mCenterToCamNorm);

                // amount dragging in sphere from center to periphery would rotate object
                float in_sphere_angle = LLMathConst.F_PI_BY_TWO;
                float dist_to_tangent_point = mRadiusMeters;
                if (!is_approx_zero(mCenterToProfilePlaneMag))
                {
                    dist_to_tangent_point = MathF.Sqrt(mRadiusMeters * mRadiusMeters - mCenterToProfilePlaneMag * mCenterToProfilePlaneMag);
                    in_sphere_angle = MathF.Atan2(dist_to_tangent_point, mCenterToProfilePlaneMag);
                }

                LLVector3 profile_center_to_intersection = intersection - (center + mCenterToProfilePlane);
                float dist_to_intersection = profile_center_to_intersection.normVec();
                float angle2 = (-1f + dist_to_intersection / dist_to_tangent_point) * in_sphere_angle;

                LLVector3 axis2;
                if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                {
                    axis2 = LLVector3.Cross(new LLVector3(-1f, 0f, 0f), profile_center_to_intersection);
                }
                else
                {
                    axis2 = LLVector3.Cross(cam - center, profile_center_to_intersection);
                    axis2.normVec();
                }
                return sphere_rot * LLQuaternion.AngleAxis(angle2, axis2);
            }
        }

        // LLManipRotate::getConstraintAxis()
        private LLVector3 getConstraintAxis()
        {
            LLVector3 axis = LLVector3.zero;
            if (EManipPart.LL_ROT_ROLL == mManipPart)
            {
                axis = mCenterToCamNorm;
            }
            else
            {
                int axis_dir = mManipPart - EManipPart.LL_ROT_X;
                if ((axis_dir >= (int)EManipPart.LL_NO_PART) && (axis_dir < (int)EManipPart.LL_Z_ARROW))
                {
                    SetComponent(ref axis, axis_dir, 1f);
                }
                else
                {
                    // LL_WARNS() << "Got bogus hit part in LLManipRotate::getConstraintAxis():" << mManipPart
                    axis.X = 1f;
                }

                LLQuaternion grid_rotation = mObjectSelection.GridRotation;

                if (hasFirstMoveableNode())
                {
                    // *FIX: get agent local attachment grid working
                    // Put rotation into frame of first selected root object
                    axis = axis * grid_rotation;
                }
            }

            return axis;
        }

        // LLManipRotate::dragConstrained()
        private LLQuaternion dragConstrained(int x, int y)
        {
            bool has_first_object_node = hasFirstMoveableNode();
            LLVector3 constraint_axis = getConstraintAxis();
            LLVector3 center = mRotationCenter;

            float angle = 0f;

            // build snap axes
            LLQuaternion grid_rotation = mObjectSelection.GridRotation;

            LLVector3 axis1;
            LLVector3 axis2;

            LLVector3 test_axis = constraint_axis;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_ATTACHMENT)
            {
                test_axis = test_axis * ~grid_rotation;
            }
            else if (mObjectSelection.GridMode == EGridMode.GRID_MODE_REF_OBJECT)
            {
                test_axis = test_axis * ~grid_rotation;
            }
            test_axis.abs();

            // find closest global axis to constraint axis;
            if (test_axis.X > test_axis.Y && test_axis.X > test_axis.Z)
            {
                axis1 = LLVector3.y_axis;
            }
            else if (test_axis.Y > test_axis.Z)
            {
                axis1 = LLVector3.z_axis;
            }
            else
            {
                axis1 = LLVector3.x_axis;
            }

            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_ATTACHMENT)
            {
                axis1 = axis1 * grid_rotation;
            }
            else if (mObjectSelection.GridMode == EGridMode.GRID_MODE_REF_OBJECT)
            {
                axis1 = axis1 * grid_rotation;
            }

            //project axis onto constraint plane
            axis1 -= LLVector3.Dot(axis1, constraint_axis) * constraint_axis;
            axis1.normVec();

            // calculate third and final axis
            axis2 = LLVector3.Cross(constraint_axis, axis1);

            bool snap_enabled = mObjectSelection.GetBOOL("SnapEnabled", true);

            //F32 axis_onto_cam = llabs( constraint_axis * mCenterToCamNorm );
            if (mCamEdgeOn)
            {
                // We're looking at the ring edge-on.
                LLVector3 snap_plane_center = (center + (constraint_axis * mRadiusMeters * 0.5f));
                LLVector3 cam_to_snap_plane;
                if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                {
                    cam_to_snap_plane = new LLVector3(1f, 0f, 0f);
                }
                else
                {
                    cam_to_snap_plane = snap_plane_center - mHost.CameraOrigin;
                    cam_to_snap_plane.normVec();
                }

                bool hit = getMousePointOnPlaneAgent(out LLVector3 projected_mouse, x, y, snap_plane_center, constraint_axis);
                projected_mouse -= snap_plane_center;

                if (snap_enabled)
                {
                    int snap_plane = 0;

                    float dot = LLVector3.Dot(cam_to_snap_plane, constraint_axis);
                    if (LLMathConst.llabs(dot) < 0.01f)
                    {
                        // looking at ring edge on, project onto view plane and check if mouse is past ring
                        getMousePointOnPlaneAgent(out projected_mouse, x, y, snap_plane_center, cam_to_snap_plane);
                        projected_mouse -= snap_plane_center;
                        dot = LLVector3.Dot(projected_mouse, constraint_axis);
                        if (LLVector3.Dot(projected_mouse, constraint_axis) > 0)
                        {
                            snap_plane = 1;
                        }
                        projected_mouse -= dot * constraint_axis;
                    }
                    else if (dot > 0f)
                    {
                        // look for mouse position outside and in front of snap circle
                        if (hit && projected_mouse.magVec() > SNAP_GUIDE_INNER_RADIUS * mRadiusMeters && LLVector3.Dot(projected_mouse, cam_to_snap_plane) < 0f)
                        {
                            snap_plane = 1;
                        }
                    }
                    else
                    {
                        // look for mouse position inside or in back of snap circle
                        if (projected_mouse.magVec() < SNAP_GUIDE_INNER_RADIUS * mRadiusMeters || LLVector3.Dot(projected_mouse, cam_to_snap_plane) > 0f || !hit)
                        {
                            snap_plane = 1;
                        }
                    }

                    if (snap_plane == 0)
                    {
                        // try other plane
                        snap_plane_center = (center - (constraint_axis * mRadiusMeters * 0.5f));
                        if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                        {
                            cam_to_snap_plane = new LLVector3(1f, 0f, 0f);
                        }
                        else
                        {
                            cam_to_snap_plane = snap_plane_center - mHost.CameraOrigin;
                            cam_to_snap_plane.normVec();
                        }

                        hit = getMousePointOnPlaneAgent(out projected_mouse, x, y, snap_plane_center, constraint_axis);
                        projected_mouse -= snap_plane_center;

                        dot = LLVector3.Dot(cam_to_snap_plane, constraint_axis);
                        if (LLMathConst.llabs(dot) < 0.01f)
                        {
                            // looking at ring edge on, project onto view plane and check if mouse is past ring
                            getMousePointOnPlaneAgent(out projected_mouse, x, y, snap_plane_center, cam_to_snap_plane);
                            projected_mouse -= snap_plane_center;
                            dot = LLVector3.Dot(projected_mouse, constraint_axis);
                            if (LLVector3.Dot(projected_mouse, constraint_axis) < 0)
                            {
                                snap_plane = 2;
                            }
                            projected_mouse -= dot * constraint_axis;
                        }
                        else if (dot < 0f)
                        {
                            // look for mouse position outside and in front of snap circle
                            if (hit && projected_mouse.magVec() > SNAP_GUIDE_INNER_RADIUS * mRadiusMeters && LLVector3.Dot(projected_mouse, cam_to_snap_plane) < 0f)
                            {
                                snap_plane = 2;
                            }
                        }
                        else
                        {
                            // look for mouse position inside or in back of snap circle
                            if (projected_mouse.magVec() < SNAP_GUIDE_INNER_RADIUS * mRadiusMeters || LLVector3.Dot(projected_mouse, cam_to_snap_plane) > 0f || !hit)
                            {
                                snap_plane = 2;
                            }
                        }
                    }

                    if (snap_plane > 0)
                    {
                        LLVector3 cam_at_axis;
                        if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                        {
                            cam_at_axis = new LLVector3(1f, 0f, 0f);
                        }
                        else
                        {
                            cam_at_axis = snap_plane_center - mHost.CameraOrigin;
                            cam_at_axis.normVec();
                        }

                        // first, project mouse onto screen plane at point tangent to rotation radius.
                        getMousePointOnPlaneAgent(out projected_mouse, x, y, snap_plane_center, cam_at_axis);
                        // project that point onto rotation plane
                        projected_mouse -= snap_plane_center;
                        projected_mouse -= LLVector3.projected_vec(projected_mouse, constraint_axis);

                        float mouse_lateral_dist = LLMathConst.llmin(SNAP_GUIDE_INNER_RADIUS * mRadiusMeters, projected_mouse.magVec());
                        float mouse_depth = SNAP_GUIDE_INNER_RADIUS * mRadiusMeters;
                        if (LLMathConst.llabs(mouse_lateral_dist) > 0.01f)
                        {
                            mouse_depth = MathF.Sqrt((SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) * (SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) -
                                                (mouse_lateral_dist * mouse_lateral_dist));
                        }
                        LLVector3 projected_camera_at = cam_at_axis - LLVector3.projected_vec(cam_at_axis, constraint_axis);
                        projected_mouse -= mouse_depth * projected_camera_at;

                        if (!mInSnapRegime)
                        {
                            mSmoothRotate = true;
                        }
                        mInSnapRegime = true;
                        // 0 to 360 deg
                        float mouse_angle = (MathF.Atan2(LLVector3.Dot(projected_mouse, axis1), LLVector3.Dot(projected_mouse, axis2)) * LLMathConst.RAD_TO_DEG + 360f) % 360f;

                        float relative_mouse_angle = (mouse_angle + (SNAP_ANGLE_DETENTE / 2)) % SNAP_ANGLE_INCREMENT;

                        getObjectAxisClosestToMouse(out LLVector3 object_axis);
                        if (has_first_object_node)
                        {
                            object_axis = object_axis * firstNodeSavedRotation();
                        }

                        // project onto constraint plane
                        object_axis = object_axis - (LLVector3.Dot(object_axis, getConstraintAxis())) * getConstraintAxis();
                        object_axis.normVec();

                        if (relative_mouse_angle < SNAP_ANGLE_DETENTE)
                        {
                            float quantized_mouse_angle = mouse_angle - (relative_mouse_angle - (SNAP_ANGLE_DETENTE * 0.5f));
                            angle = (quantized_mouse_angle * LLMathConst.DEG_TO_RAD) - MathF.Atan2(LLVector3.Dot(object_axis, axis1), LLVector3.Dot(object_axis, axis2));
                        }
                        else
                        {
                            angle = (mouse_angle * LLMathConst.DEG_TO_RAD) - MathF.Atan2(LLVector3.Dot(object_axis, axis1), LLVector3.Dot(object_axis, axis2));
                        }
                        return LLQuaternion.AngleAxis(-angle, constraint_axis);
                    }
                    else
                    {
                        if (mInSnapRegime)
                        {
                            mSmoothRotate = true;
                        }
                        mInSnapRegime = false;
                    }
                }
                else
                {
                    if (mInSnapRegime)
                    {
                        mSmoothRotate = true;
                    }
                    mInSnapRegime = false;
                }

                if (!mInSnapRegime)
                {
                    LLVector3 up_from_axis = LLVector3.Cross(mCenterToCamNorm, constraint_axis);
                    up_from_axis.normVec();
                    getMousePointOnPlaneAgent(out LLVector3 cur_intersection, x, y, center, mCenterToCam);
                    cur_intersection -= center;
                    mMouseCur = LLVector3.projected_vec(cur_intersection, up_from_axis);
                    float mouse_depth = SNAP_GUIDE_INNER_RADIUS * mRadiusMeters;
                    float mouse_dist_sqrd = mMouseCur.magVecSquared();
                    if (mouse_dist_sqrd > 0.0001f)
                    {
                        mouse_depth = MathF.Sqrt((SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) * (SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) -
                                            mouse_dist_sqrd);
                    }
                    LLVector3 projected_center_to_cam = mCenterToCamNorm - LLVector3.projected_vec(mCenterToCamNorm, constraint_axis);
                    mMouseCur += mouse_depth * projected_center_to_cam;

                    float dist = LLVector3.Dot(cur_intersection, up_from_axis) - LLVector3.Dot(mMouseDown, up_from_axis);
                    angle = dist / (SNAP_GUIDE_INNER_RADIUS * mRadiusMeters) * -LLMathConst.F_PI_BY_TWO;
                }
            }
            else
            {
                getMousePointOnPlaneAgent(out LLVector3 projected_mouse, x, y, center, constraint_axis);
                projected_mouse -= center;
                mMouseCur = projected_mouse;
                mMouseCur.normVec();

                if (!has_first_object_node)
                {
                    return LLQuaternion.DEFAULT;
                }

                if (snap_enabled && projected_mouse.magVec() > SNAP_GUIDE_INNER_RADIUS * mRadiusMeters)
                {
                    if (!mInSnapRegime)
                    {
                        mSmoothRotate = true;
                    }
                    mInSnapRegime = true;
                    // 0 to 360 deg
                    float mouse_angle = (MathF.Atan2(LLVector3.Dot(projected_mouse, axis1), LLVector3.Dot(projected_mouse, axis2)) * LLMathConst.RAD_TO_DEG + 360f) % 360f;

                    float relative_mouse_angle = (mouse_angle + (SNAP_ANGLE_DETENTE / 2)) % SNAP_ANGLE_INCREMENT;

                    getObjectAxisClosestToMouse(out LLVector3 object_axis);
                    object_axis = object_axis * firstNodeSavedRotation();

                    // project onto constraint plane
                    object_axis = object_axis - (LLVector3.Dot(object_axis, getConstraintAxis())) * getConstraintAxis();
                    object_axis.normVec();

                    if (relative_mouse_angle < SNAP_ANGLE_DETENTE)
                    {
                        float quantized_mouse_angle = mouse_angle - (relative_mouse_angle - (SNAP_ANGLE_DETENTE * 0.5f));
                        angle = (quantized_mouse_angle * LLMathConst.DEG_TO_RAD) - MathF.Atan2(LLVector3.Dot(object_axis, axis1), LLVector3.Dot(object_axis, axis2));
                    }
                    else
                    {
                        angle = (mouse_angle * LLMathConst.DEG_TO_RAD) - MathF.Atan2(LLVector3.Dot(object_axis, axis1), LLVector3.Dot(object_axis, axis2));
                    }
                    return LLQuaternion.AngleAxis(-angle, constraint_axis);
                }
                else
                {
                    if (mInSnapRegime)
                    {
                        mSmoothRotate = true;
                    }
                    mInSnapRegime = false;
                }

                LLVector3 cross_product = LLVector3.Cross(mMouseDown, mMouseCur);
                angle = MathF.Atan2(MathF.Sqrt(LLVector3.Dot(cross_product, cross_product)), LLVector3.Dot(mMouseCur, mMouseDown));
                float dir = LLVector3.Dot(cross_product, constraint_axis);  // cross product
                if (dir < 0f)
                {
                    angle *= -1f;
                }
            }

            float rot_step = (float)ManipState.ExtraNumber(Extras, "rotation_step", 1.0);
            float step_size = LLMathConst.DEG_TO_RAD * rot_step;
            angle -= angle % step_size;

            return LLQuaternion.AngleAxis(angle, constraint_axis);
        }

        // LLManipRotate::intersectMouseWithSphere()
        private LLVector3 intersectMouseWithSphere(int x, int y, LLVector3 sphere_center, float sphere_radius)
        {
            mouseToRay(x, y, out LLVector3 ray_pt, out LLVector3 ray_dir);
            return intersectRayWithSphere(ray_pt, ray_dir, sphere_center, sphere_radius);
        }

        // LLManipRotate::intersectRayWithSphere()
        private static LLVector3 intersectRayWithSphere(LLVector3 ray_pt, LLVector3 ray_dir, LLVector3 sphere_center, float sphere_radius)
        {
            LLVector3 ray_pt_to_center = sphere_center - ray_pt;
            float center_distance = ray_pt_to_center.normVec();

            float dot = LLVector3.Dot(ray_dir, ray_pt_to_center);

            if (dot == 0f)
            {
                return LLVector3.zero;
            }

            // point which ray hits plane centered on sphere origin, facing ray origin
            LLVector3 intersection_sphere_plane = ray_pt + (ray_dir * center_distance / dot);
            // vector from sphere origin to the point, normalized to sphere radius
            LLVector3 sphere_center_to_intersection = (intersection_sphere_plane - sphere_center) / sphere_radius;

            float dist_squared = sphere_center_to_intersection.magVecSquared();
            LLVector3 result;

            if (dist_squared > 1f)
            {
                result = sphere_center_to_intersection;
                result.normVec();
            }
            else
            {
                result = sphere_center_to_intersection - ray_dir * MathF.Sqrt(1f - dist_squared);
            }

            return result;
        }

        // Utility function.  Should probably be moved to another class.
        // x,y - mouse position in scaled window coordinates (NOT GL viewport coordinates)
        // LLManipRotate::mouseToRay()
        private void mouseToRay(int x, int y, out LLVector3 ray_pt, out LLVector3 ray_dir)
        {
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                float mouse_x = (((float)x / mHost.WorldViewWidthScaled) - 0.5f) / mObjectSelection.HudZoom;
                float mouse_y = ((((float)y) / mHost.WorldViewHeightScaled) - 0.5f) / mObjectSelection.HudZoom;

                ray_pt = new LLVector3(-1f, -mouse_x, mouse_y);
                ray_dir = new LLVector3(1f, 0f, 0f);
            }
            else
            {
                ray_pt = mHost.CameraOrigin;
                ray_dir = mHost.MouseDirectionGlobal(x, y);
            }
        }

        // LLManipRotate::highlightManipulators()
        public override void highlightManipulators(int x, int y)
        {
            mHighlightedPart = EManipPart.LL_NO_PART;

            //LLBBox bbox = LLSelectMgr::getInstance()->getBBoxOfSelection();
            if (!hasFirstMoveableObject())
            {
                return;
            }

            LLVector3 rotation_center = mRotationCenter;

            LLQuaternion grid_rotation = mObjectSelection.GridRotation;

            LLVector3 rot_x_axis = LLVector3.x_axis * grid_rotation;
            LLVector3 rot_y_axis = LLVector3.y_axis * grid_rotation;
            LLVector3 rot_z_axis = LLVector3.z_axis * grid_rotation;

            float proj_rot_x_axis = LLMathConst.llabs(LLVector3.Dot(rot_x_axis, mCenterToCamNorm));
            float proj_rot_y_axis = LLMathConst.llabs(LLVector3.Dot(rot_y_axis, mCenterToCamNorm));
            float proj_rot_z_axis = LLMathConst.llabs(LLVector3.Dot(rot_z_axis, mCenterToCamNorm));

            float min_select_distance = 0f;
            float cur_select_distance = 0f;

            // test x
            getMousePointOnPlaneAgent(out LLVector3 mouse_dir_x, x, y, rotation_center, rot_x_axis);
            mouse_dir_x -= rotation_center;
            // push intersection point out when working at obtuse angle to make ring easier to hit
            mouse_dir_x = mouse_dir_x * (1f + (1f - LLMathConst.llabs(LLVector3.Dot(rot_x_axis, mCenterToCamNorm))) * 0.1f);

            // test y
            getMousePointOnPlaneAgent(out LLVector3 mouse_dir_y, x, y, rotation_center, rot_y_axis);
            mouse_dir_y -= rotation_center;
            mouse_dir_y = mouse_dir_y * (1f + (1f - LLMathConst.llabs(LLVector3.Dot(rot_y_axis, mCenterToCamNorm))) * 0.1f);

            // test z
            getMousePointOnPlaneAgent(out LLVector3 mouse_dir_z, x, y, rotation_center, rot_z_axis);
            mouse_dir_z -= rotation_center;
            mouse_dir_z = mouse_dir_z * (1f + (1f - LLMathConst.llabs(LLVector3.Dot(rot_z_axis, mCenterToCamNorm))) * 0.1f);

            // test roll
            getMousePointOnPlaneAgent(out LLVector3 intersection_roll, x, y, rotation_center, mCenterToCamNorm);
            intersection_roll -= rotation_center;

            float dist_x = mouse_dir_x.normVec();
            float dist_y = mouse_dir_y.normVec();
            float dist_z = mouse_dir_z.normVec();

            float distance_threshold = (MAX_MANIP_SELECT_DISTANCE * mRadiusMeters) / mHost.WorldViewHeightScaled;

            if (LLMathConst.llabs(dist_x - mRadiusMeters) * LLMathConst.llmax(0.05f, proj_rot_x_axis) < distance_threshold)
            {
                // selected x
                cur_select_distance = dist_x * LLVector3.Dot(mouse_dir_x, mCenterToCamNorm);
                if (cur_select_distance >= -0.05f && (min_select_distance == 0f || cur_select_distance > min_select_distance))
                {
                    min_select_distance = cur_select_distance;
                    mHighlightedPart = EManipPart.LL_ROT_X;
                }
            }
            if (LLMathConst.llabs(dist_y - mRadiusMeters) * LLMathConst.llmax(0.05f, proj_rot_y_axis) < distance_threshold)
            {
                // selected y
                cur_select_distance = dist_y * LLVector3.Dot(mouse_dir_y, mCenterToCamNorm);
                if (cur_select_distance >= -0.05f && (min_select_distance == 0f || cur_select_distance > min_select_distance))
                {
                    min_select_distance = cur_select_distance;
                    mHighlightedPart = EManipPart.LL_ROT_Y;
                }
            }
            if (LLMathConst.llabs(dist_z - mRadiusMeters) * LLMathConst.llmax(0.05f, proj_rot_z_axis) < distance_threshold)
            {
                // selected z
                cur_select_distance = dist_z * LLVector3.Dot(mouse_dir_z, mCenterToCamNorm);
                if (cur_select_distance >= -0.05f && (min_select_distance == 0f || cur_select_distance > min_select_distance))
                {
                    min_select_distance = cur_select_distance;
                    mHighlightedPart = EManipPart.LL_ROT_Z;
                }
            }

            // test for edge-on intersections
            if (proj_rot_x_axis < 0.05f)
            {
                if ((proj_rot_y_axis > 0.05f && (dist_y * LLMathConst.llabs(LLVector3.Dot(mouse_dir_y, rot_x_axis)) < distance_threshold) && dist_y < mRadiusMeters) ||
                    (proj_rot_z_axis > 0.05f && (dist_z * LLMathConst.llabs(LLVector3.Dot(mouse_dir_z, rot_x_axis)) < distance_threshold) && dist_z < mRadiusMeters))
                {
                    mHighlightedPart = EManipPart.LL_ROT_X;
                }
            }

            if (proj_rot_y_axis < 0.05f)
            {
                if ((proj_rot_x_axis > 0.05f && (dist_x * LLMathConst.llabs(LLVector3.Dot(mouse_dir_x, rot_y_axis)) < distance_threshold) && dist_x < mRadiusMeters) ||
                    (proj_rot_z_axis > 0.05f && (dist_z * LLMathConst.llabs(LLVector3.Dot(mouse_dir_z, rot_y_axis)) < distance_threshold) && dist_z < mRadiusMeters))
                {
                    mHighlightedPart = EManipPart.LL_ROT_Y;
                }
            }

            if (proj_rot_z_axis < 0.05f)
            {
                if ((proj_rot_x_axis > 0.05f && (dist_x * LLMathConst.llabs(LLVector3.Dot(mouse_dir_x, rot_z_axis)) < distance_threshold) && dist_x < mRadiusMeters) ||
                    (proj_rot_y_axis > 0.05f && (dist_y * LLMathConst.llabs(LLVector3.Dot(mouse_dir_y, rot_z_axis)) < distance_threshold) && dist_y < mRadiusMeters))
                {
                    mHighlightedPart = EManipPart.LL_ROT_Z;
                }
            }

            // test for roll
            if (mHighlightedPart == EManipPart.LL_NO_PART)
            {
                float roll_distance = intersection_roll.magVec();
                float width_meters = WIDTH_PIXELS * mRadiusMeters / RADIUS_PIXELS;

                // use larger distance threshold for roll as it is checked only if something else wasn't highlighted
                if (LLMathConst.llabs(roll_distance - (mRadiusMeters + (width_meters * 2f))) < distance_threshold * 2f)
                {
                    mHighlightedPart = EManipPart.LL_ROT_ROLL;
                }
                else if (roll_distance < mRadiusMeters)
                {
                    mHighlightedPart = EManipPart.LL_ROT_GENERAL;
                }
            }
        }

        // LLManipRotate::getObjectAxisClosestToMouse()
        private int getObjectAxisClosestToMouse(out LLVector3 object_axis)
        {
            if (!hasFirstMoveableNode())
            {
                object_axis = LLVector3.zero;
                return -1;
            }

            LLQuaternion obj_rotation = firstNodeSavedRotation();
            LLVector3 mouse_down_object = mMouseDown * ~obj_rotation;
            LLVector3 mouse_down_abs = mouse_down_object;
            mouse_down_abs.abs();

            int axis_index = 0;
            if (mouse_down_abs.X > mouse_down_abs.Y && mouse_down_abs.X > mouse_down_abs.Z)
            {
                if (mouse_down_object.X > 0f)
                {
                    object_axis = LLVector3.x_axis;
                }
                else
                {
                    object_axis = x_axis_neg;
                }
                axis_index = VX;
            }
            else if (mouse_down_abs.Y > mouse_down_abs.Z)
            {
                if (mouse_down_object.Y > 0f)
                {
                    object_axis = LLVector3.y_axis;
                }
                else
                {
                    object_axis = y_axis_neg;
                }
                axis_index = VY;
            }
            else
            {
                if (mouse_down_object.Z > 0f)
                {
                    object_axis = LLVector3.z_axis;
                }
                else
                {
                    object_axis = z_axis_neg;
                }
                axis_index = VZ;
            }

            return axis_index;
        }

        //virtual
        // LLManipRotate::canAffectSelection(): verbatim in the library ("can_rotate")
        public override bool canAffectSelection() => ManipState.ExtraBool(Extras, "can_rotate");

        // ---- helpers ----

        private string str(string name) => mObjectSelection.GetString(name);

        /// <summary>llmath.h is_approx_zero(F32).</summary>
        private static bool is_approx_zero(float f) => (-LLMathConst.F_APPROXIMATELY_ZERO < f) && (f < LLMathConst.F_APPROXIMATELY_ZERO);

        /// <summary>v4math.h lerp(LLVector4, LLVector4, u).</summary>
        private static LLVector4 lerp4(LLVector4 a, LLVector4 b, float u) => new LLVector4(
            a.X + (b.X - a.X) * u, a.Y + (b.Y - a.Y) * u, a.Z + (b.Z - a.Z) * u, a.W + (b.W - a.W) * u);

        // ---- llrender2dutils.cpp shapes (gGL.pushUIMatrix / translateUI are the modelview here) ----

        // gl_arc_2d()
        private void gl_arc_2d(float center_x, float center_y, float radius, int steps, bool filled, float start_angle, float end_angle)
        {
            if (end_angle < start_angle)
            {
                end_angle += LLMathConst.F_TWO_PI;
            }

            gGL.pushMatrix();
            {
                gGL.translatef(center_x, center_y, 0f);

                // Inexact, but reasonably fast.
                float delta = (end_angle - start_angle) / steps;
                float sin_delta = MathF.Sin(delta);
                float cos_delta = MathF.Cos(delta);
                float x = MathF.Cos(start_angle) * radius;
                float y = MathF.Sin(start_angle) * radius;

                var pts = new List<LLVector3>();
                if (filled)
                {
                    // make sure circle is complete
                    steps += 1;
                }

                while (steps-- > 0)
                {
                    // Successive rotations
                    pts.Add(new LLVector3(x, y, 0f));
                    float x_new = x * cos_delta - y * sin_delta;
                    y = x * sin_delta + y * cos_delta;
                    x = x_new;
                }
                if (filled)
                {
                    emitFan(pts);
                }
                else
                {
                    emitLineStrip(pts, false);   // LINE_STRIP
                }
            }
            gGL.popMatrix();
        }

        // gl_circle_2d()
        private void gl_circle_2d(float center_x, float center_y, float radius, int steps, bool filled)
        {
            gGL.pushMatrix();
            {
                gGL.translatef(center_x, center_y, 0f);

                // Inexact, but reasonably fast.
                float delta = LLMathConst.F_TWO_PI / steps;
                float sin_delta = MathF.Sin(delta);
                float cos_delta = MathF.Cos(delta);
                float x = radius;
                float y = 0f;

                var pts = new List<LLVector3>();
                if (filled)
                {
                    // make sure circle is complete
                    steps += 1;
                }

                while (steps-- > 0)
                {
                    // Successive rotations
                    pts.Add(new LLVector3(x, y, 0f));
                    float x_new = x * cos_delta - y * sin_delta;
                    y = x * sin_delta + y * cos_delta;
                    x = x_new;
                }
                if (filled)
                {
                    emitFan(pts);
                }
                else
                {
                    emitLineStrip(pts, true);    // LINE_LOOP
                }
            }
            gGL.popMatrix();
        }

        // Renders a ring with sides (tube shape)
        // gl_deep_circle()
        private void gl_deep_circle(float radius, float depth, int steps)
        {
            float x = radius;
            float y = 0f;
            float angle_delta = LLMathConst.F_TWO_PI / (float)steps;
            var strip = new List<LLVector3>();
            var colors = new List<LLColor4>();
            int step = steps + 1; // An extra step to close the circle.
            while (step-- > 0)
            {
                strip.Add(new LLVector3(x, y, depth));
                colors.Add(mColor);
                strip.Add(new LLVector3(x, y, 0f));
                colors.Add(mColor);

                float x_new = x * MathF.Cos(angle_delta) - y * MathF.Sin(angle_delta);
                y = x * MathF.Sin(angle_delta) + y * MathF.Cos(angle_delta);
                x = x_new;
            }
            emitStrip(strip, colors);
        }

        // gl_ring()
        private void gl_ring(float radius, float width, LLColor4 center_color, LLColor4 side_color, int steps, bool render_center)
        {
            gGL.pushMatrix();
            {
                gGL.translatef(0f, 0f, -width / 2);
                if (render_center)
                {
                    setColor(center_color);
                    gl_deep_circle(radius, width, steps);
                }
                else
                {
                    setColor(side_color);
                    gl_washer_2d(radius, radius - width, steps, side_color, side_color);
                    gGL.translatef(0f, 0f, width);
                    gl_washer_2d(radius - width, radius, steps, side_color, side_color);
                }
            }
            gGL.popMatrix();
        }

        // Draws the area between two concentric circles, like
        // a doughnut or washer.
        // gl_washer_2d()
        private void gl_washer_2d(float outer_radius, float inner_radius, int steps, LLColor4 inner_color, LLColor4 outer_color)
        {
            float DELTA = LLMathConst.F_TWO_PI / steps;
            float SIN_DELTA = MathF.Sin(DELTA);
            float COS_DELTA = MathF.Cos(DELTA);

            float x1 = outer_radius;
            float y1 = 0f;
            float x2 = inner_radius;
            float y2 = 0f;

            var strip = new List<LLVector3>();
            var colors = new List<LLColor4>();
            steps += 1; // An extra step to close the circle.
            while (steps-- > 0)
            {
                strip.Add(new LLVector3(x1, y1, 0f));
                colors.Add(outer_color);
                strip.Add(new LLVector3(x2, y2, 0f));
                colors.Add(inner_color);

                float x1_new = x1 * COS_DELTA - y1 * SIN_DELTA;
                y1 = x1 * SIN_DELTA + y1 * COS_DELTA;
                x1 = x1_new;

                float x2_new = x2 * COS_DELTA - y2 * SIN_DELTA;
                y2 = x2 * SIN_DELTA + y2 * COS_DELTA;
                x2 = x2_new;
            }
            emitStrip(strip, colors);
            mColor = outer_color;
        }

        // The current colour (gGL.color4fv): ManipGL keeps its own privately, so these shapes track it too.
        private LLColor4 mColor = LLColor4.white;

        private void setColor(LLColor4 c)
        {
            mColor = c;
            gGL.color4fv(c);
        }

        /// <summary>A TRIANGLE_STRIP as triangles (GL's alternating winding), culling back faces under mCullFace.</summary>
        private void emitStrip(List<LLVector3> pts, List<LLColor4> colors)
        {
            gGL.begin(ManipGL.Mode.TRIANGLES);
            for (int i = 0; i + 2 < pts.Count; i++)
            {
                int a = i, b = i + 1, c = i + 2;
                if ((i & 1) == 1)
                {
                    // odd triangles of a strip are wound (i+1, i, i+2)
                    a = i + 1;
                    b = i;
                }
                emitTriangle(pts[a], colors[a], pts[b], colors[b], pts[c], colors[c]);
            }
            gGL.end();
        }

        /// <summary>A TRIANGLE_FAN around the frame's origin (the vertex2f(0, 0) the filled shapes start with).</summary>
        private void emitFan(List<LLVector3> pts)
        {
            LLColor4 c = mColor;
            gGL.begin(ManipGL.Mode.TRIANGLES);
            for (int i = 0; i + 1 < pts.Count; i++)
            {
                emitTriangle(LLVector3.zero, c, pts[i], c, pts[i + 1], c);
            }
            gGL.end();
        }

        private void emitTriangle(LLVector3 a, LLColor4 ca, LLVector3 b, LLColor4 cb, LLVector3 c, LLColor4 cc)
        {
            if (mCullFace && !isFrontFacing(a, b, c))
            {
                return;
            }
            gGL.color4fv(ca);
            gGL.vertex3fv(a);
            gGL.color4fv(cb);
            gGL.vertex3fv(b);
            gGL.color4fv(cc);
            gGL.vertex3fv(c);
        }

        /// <summary>GL_CULL_FACE with the default front face (GL_CCW): counter-clockwise as the camera sees it.</summary>
        private bool isFrontFacing(LLVector3 a, LLVector3 b, LLVector3 c)
        {
            LLVector3 wa = gGL.Transform(a);
            LLVector3 wb = gGL.Transform(b);
            LLVector3 wc = gGL.Transform(c);
            LLVector3 normal = LLVector3.Cross(wb - wa, wc - wa);
            LLVector3 to_eye;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                // the HUD camera looks down +x
                to_eye = new LLVector3(-1f, 0f, 0f);
            }
            else
            {
                to_eye = mHost.CameraOrigin - wa;
            }
            return LLVector3.Dot(normal, to_eye) > 0f;
        }

        /// <summary>LINE_STRIP / LINE_LOOP as LINES.</summary>
        private void emitLineStrip(List<LLVector3> pts, bool loop)
        {
            gGL.begin(ManipGL.Mode.LINES);
            for (int i = 0; i + 1 < pts.Count; i++)
            {
                gGL.vertex3fv(pts[i]);
                gGL.vertex3fv(pts[i + 1]);
            }
            if (loop && pts.Count > 2)
            {
                gGL.vertex3fv(pts[pts.Count - 1]);
                gGL.vertex3fv(pts[0]);
            }
            gGL.end();
        }
    }
}
