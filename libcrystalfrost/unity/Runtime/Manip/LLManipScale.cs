// libcrystalfrost - the build tools' manipulators, ported from newview/llmanipscale.cpp (see port/cf_manip_model.h).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
//
// LLManipScale with the selection's side (saving transforms, the per-object loops that scale and move the selected
// objects, the updates sent at the end) in the library (port/cf_manip_scale.cpp, whose top comment has the actions):
// handleMouseDownOnPart sends "begin"; dragCorner computes the drag's scale factor and sends "corner" (the library
// clamps it per object and runs the root / child loops); dragFace computes stretchFace()'s arguments and sends
// "face" (the library runs stretchFace); handleMouseUp sends "end". getUniform() (ScaleUniform ^ the <FS:Zi>
// middle-mouse invert) is this side's, so every drag action carries it.
//
// Not ported: glPolygonOffset(-2, -2) around the handles (ManipGL has no polygon offset; the handles are drawn
// without depth testing anyway), gViewerWindow->setCursor(UI_CURSOR_TOOLSCALE) (the renderer's), handleSelect's
// saveSelectedObjectTransform / status text (the library's tool does that).
using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Manip
{
    public sealed class LLManipScale : LLManip
    {
        private const float MAX_MANIP_SELECT_DISTANCE_SQUARED = 11f * 11f;
        private const float SNAP_GUIDE_SCREEN_OFFSET = 0.05f;
        private const float SNAP_GUIDE_SCREEN_LENGTH = 0.7f;
        private const float SELECTED_MANIPULATOR_SCALE = 1.2f;
        private const float MANIPULATOR_SCALE_HALF_LIFE = 0.07f;
        private const float OO_SQRT3 = 0.577350269189625764509f;   // llmath.h

        public const int NUM_MANIPULATORS = 14;

        // llmanipscale.h EScaleManipulatorType
        private enum EScaleManipulatorType
        {
            SCALE_MANIP_CORNER,
            SCALE_MANIP_FACE,
        }

        // llmanipscale.h ESnapRegimes
        [Flags]
        private enum ESnapRegimes
        {
            SNAP_REGIME_NONE = 0, //!< The cursor is not in either of the snap regimes.
            SNAP_REGIME_UPPER = 0x1, //!< The cursor is, non-exclusively, in the first of the snap regimes. Prefer to treat as bitmask.
            SNAP_REGIME_LOWER = 0x2, //!< The cursor is, non-exclusively, in the second of the snap regimes. Prefer to treat as bitmask.
        }

        private static readonly EManipPart[] MANIPULATOR_IDS =
        {
            EManipPart.LL_CORNER_NNN,
            EManipPart.LL_CORNER_NNP,
            EManipPart.LL_CORNER_NPN,
            EManipPart.LL_CORNER_NPP,
            EManipPart.LL_CORNER_PNN,
            EManipPart.LL_CORNER_PNP,
            EManipPart.LL_CORNER_PPN,
            EManipPart.LL_CORNER_PPP,
            EManipPart.LL_FACE_POSZ,
            EManipPart.LL_FACE_POSX,
            EManipPart.LL_FACE_POSY,
            EManipPart.LL_FACE_NEGX,
            EManipPart.LL_FACE_NEGY,
            EManipPart.LL_FACE_NEGZ,
        };

        private struct ManipulatorHandle
        {
            public LLVector3 mPosition;
            public EManipPart mManipID;
            public EScaleManipulatorType mType;

            public ManipulatorHandle(LLVector3 pos, EManipPart id, EScaleManipulatorType type)
            {
                mPosition = pos;
                mManipID = id;
                mType = type;
            }
        }

        // llmanipscale.h compare_manipulators (the std::set's order)
        private static int CompareManipulators(ManipulatorHandle a, ManipulatorHandle b)
        {
            if (a.mType != b.mType)
                return a.mType < b.mType ? -1 : 1;
            else if (a.mPosition.Z != b.mPosition.Z)
                return a.mPosition.Z < b.mPosition.Z ? -1 : 1;
            else
                return a.mManipID < b.mManipID ? -1 : (a.mManipID > b.mManipID ? 1 : 0);
        }

        private static bool mInvertUniform = false;  // <FS:Zi> Add middle mouse control for switching uniform scaling on the fly

        private float mScaledBoxHandleSize = 1f; //!< Handle size after scaling for selection feedback.
        // Firestorm's globals, in the agent frame (doubles, as LLVector3d): constant over a drag
        private LLVector3d mDragStartPointGlobal;
        private LLVector3d mDragStartCenterGlobal; //!< The center of the bounding box of all selected objects at time of drag start.
        private LLVector3d mDragPointGlobal;
        private LLVector3d mDragFarHitGlobal;
        private int mLastMouseX = -1;
        private int mLastMouseY = -1;
        private readonly List<ManipulatorHandle> mProjectedManipulators = new List<ManipulatorHandle>();
        private readonly LLVector4[] mManipulatorVertices = new LLVector4[14];
        private float mScaleSnapUnit1 = 1f; //!< Size of snap multiples for the upper scale.
        private float mScaleSnapUnit2 = 1f; //!< Size of snap multiples for the lower scale.
        private LLVector3 mScalePlaneNormal1; //!< Normal of plane in which scale occurs that most faces camera.
        private LLVector3 mScalePlaneNormal2; //!< Normal of plane in which scale occurs that most faces camera.
        private LLVector3 mSnapGuideDir1; //!< The direction in which the upper snap guide tick marks face.
        private LLVector3 mSnapGuideDir2; //!< The direction in which the lower snap guide tick marks face.
        private LLVector3 mSnapDir1; //!< The direction in which the upper snap guides face.
        private LLVector3 mSnapDir2; //!< The direction in which the lower snap guides face.
        private float mSnapRegimeOffset = 0f; //!< How far off the scale axis centerline the mouse can be before it exits/enters the snap regime.
        private float mTickPixelSpacing1 = 0f; //!< The pixel spacing between snap guide tick marks for the upper scale.
        private float mTickPixelSpacing2 = 0f; //!< The pixel spacing between snap guide tick marks for the lower scale.
        private float mSnapGuideLength = 0f;
        private LLVector3 mScaleCenter; //!< The location of the origin of the scaling operation.
        private LLVector3 mScaleDir; //!< The direction of the scaling action.  In face-dragging this is aligned with one of the cardinal axis relative to the prim, but in corner-dragging this is along the diagonal.
        private float mScaleSnappedValue = 0f; //!< The distance of the current position nearest the mouse location, measured along mScaleDir.  Is measured either from the center or from the far face/corner depending upon whether uniform scaling is true or false respectively.
        private ESnapRegimes mSnapRegime = ESnapRegimes.SNAP_REGIME_NONE; //<! Which, if any, snap regime the cursor is currently residing in.
        private readonly float[] mManipulatorScales = new float[NUM_MANIPULATORS];
        private readonly float[] mBoxHandleSize = new float[NUM_MANIPULATORS];       // The size of the handles at the corners of the bounding box
        private int mFirstClickX;
        private int mFirstClickY;
        private bool mIsFirstClick;

        public LLManipScale(IManipHost host) : base(host)
        {
            for (int i = 0; i < NUM_MANIPULATORS; i++)
            {
                mManipulatorScales[i] = 1f;
                mBoxHandleSize[i] = 1f;
            }
        }

        public override string ToolName => "scale";

        // static
        public bool getUniform()
        {
            // <FS:Zi> Add middle mouse control for switching uniform scaling on the fly
            // return gSavedSettings.getBOOL("ScaleUniform");
            return (mObjectSelection.GetBOOL("ScaleUniform") ^ mInvertUniform);
            // </FS:Zi>
        }

        public bool getShowAxes() => mObjectSelection.GetBOOL("ScaleShowAxes");

        public bool getStretchTextures() => mObjectSelection.GetBOOL("ScaleStretchTextures");

        private void conditionalHighlight(EManipPart part, LLColor4? highlight = null, LLColor4? normal = null)
        {
            LLColor4 default_highlight = new LLColor4(1f, 1f, 1f, 1f);
            LLColor4 default_normal = new LLColor4(0.7f, 0.7f, 0.7f, 0.6f);
            LLColor4 invisible = new LLColor4(0f, 0f, 0f, 0f);

            for (int i = 0; i < NUM_MANIPULATORS; i++)
            {
                if (MANIPULATOR_IDS[i] == part)
                {
                    mScaledBoxHandleSize = mManipulatorScales[i] * mBoxHandleSize[i];
                    break;
                }
            }

            if (mManipPart != EManipPart.LL_NO_PART && mManipPart != part)
            {
                gGL.color4fv(invisible);
            }
            else if (mHighlightedPart == part)
            {
                gGL.color4fv(highlight ?? default_highlight);
            }
            else
            {
                gGL.color4fv(normal ?? default_normal);
            }
        }

        public override void render(ManipGL gl)
        {
            gGL = gl;
            // LLGLDepthTest gls_depth(GL_TRUE); LLGLEnable gl_blend(GL_BLEND)
            using (gGL.DepthTest(true))
            {
                ManipBBox bbox = mObjectSelection.BBox;

                if (canAffectSelection())
                {
                    gGL.matrixModeModelview();
                    gGL.pushMatrix();
                    if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                    {
                        float zoom = mObjectSelection.HudZoom;
                        gGL.scalef(zoom, zoom, zoom);
                    }

                    ////////////////////////////////////////////////////////////////////////
                    // Calculate size of drag handles

                    const float BOX_HANDLE_BASE_SIZE = 50.0f;   // box size in pixels = BOX_HANDLE_BASE_SIZE * BOX_HANDLE_BASE_FACTOR
                    const float BOX_HANDLE_BASE_FACTOR = 0.2f;

                    //Assume that UI scale factor is equivalent for X and Y axis
                    float ui_scale_factor = mHost.UiScale;

                    if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                    {
                        for (int i = 0; i < NUM_MANIPULATORS; i++)
                        {
                            mBoxHandleSize[i] = BOX_HANDLE_BASE_SIZE * BOX_HANDLE_BASE_FACTOR / (float)mHost.ViewHeightInPixels;
                            mBoxHandleSize[i] /= mObjectSelection.HudZoom;
                            mBoxHandleSize[i] *= ui_scale_factor;
                        }
                    }
                    else
                    {
                        for (int i = 0; i < NUM_MANIPULATORS; i++)
                        {
                            LLVector3 manipulator_pos = bbox.localToAgent(unitVectorToLocalBBoxExtent(partToUnitVector(MANIPULATOR_IDS[i]), bbox));
                            float range_squared = LLVector3.dist_vec_squared(mHost.CameraOrigin, manipulator_pos);
                            float range_from_agent_squared = LLVector3.dist_vec_squared(mObjectSelection.AgentPosition, manipulator_pos);

                            // Don't draw manip if object too far away
                            if (mObjectSelection.MaxSelect >= 0f)
                            {
                                float max_select_distance = mObjectSelection.MaxSelect;
                                if (range_from_agent_squared > max_select_distance * max_select_distance)
                                {
                                    gGL.popMatrix();
                                    return;
                                }
                            }

                            if (range_squared > 0.001f * 0.001f)
                            {
                                // range != zero
                                float fraction_of_fov = BOX_HANDLE_BASE_SIZE / (float)mHost.ViewHeightInPixels;
                                float apparent_angle = fraction_of_fov * mHost.CameraView;  // radians
                                mBoxHandleSize[i] = MathF.Sqrt(range_squared) * MathF.Tan(apparent_angle) * BOX_HANDLE_BASE_FACTOR;
                            }
                            else
                            {
                                // range == zero
                                mBoxHandleSize[i] = BOX_HANDLE_BASE_FACTOR;
                            }
                            mBoxHandleSize[i] *= ui_scale_factor;
                            // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                            mBoxHandleSize[i] *= getUserEditHandleScaling();
                            // </FS:AR> [FIRE-36909]
                        }
                    }

                    ////////////////////////////////////////////////////////////////////////
                    // Draw bounding box

                    LLVector3 pos_agent = bbox.getPositionAgent();
                    LLQuaternion rot = bbox.getRotation();

                    gGL.matrixModeModelview();
                    gGL.pushMatrix();
                    {
                        gGL.translatef(pos_agent.X, pos_agent.Y, pos_agent.Z);

                        gGL.rotate(rot);

                        {
                            // LLGLEnable poly_offset(GL_POLYGON_OFFSET_FILL); glPolygonOffset( -2.f, -2.f): not ported

                            renderCorners(bbox);
                            renderFaces(bbox);

                            if (mManipPart != EManipPart.LL_NO_PART)
                            {
                                renderGuidelinesPart(bbox);
                            }
                        }
                    }
                    gGL.popMatrix();

                    if (mManipPart != EManipPart.LL_NO_PART)
                    {
                        renderSnapGuides(bbox);
                    }
                    gGL.popMatrix();

                    renderXYZ(bbox.getExtentLocal());
                }
            }
        }

        public override bool handleMouseDown(int x, int y, int mask)
        {
            bool handled = false;

            if (mHighlightedPart != EManipPart.LL_NO_PART)
            {
                handled = handleMouseDownOnPart(x, y, mask);
            }

            return handled;
        }

        // Assumes that one of the arrows on an object was hit.
        public override bool handleMouseDownOnPart(int x, int y, int mask)
        {
            bool can_scale = canAffectSelection();
            if (!can_scale)
            {
                return false;
            }

            highlightManipulators(x, y);
            EManipPart hit_part = mHighlightedPart;

            // the library: LLSelectMgr::getInstance()->enableSilhouette(false) (with the transforms, below)
            mManipPart = hit_part;

            ManipBBox bbox = mObjectSelection.BBox;
            LLVector3 box_center_agent = bbox.getCenterAgent();
            LLVector3 box_corner_agent = bbox.localToAgent(unitVectorToLocalBBoxExtent(partToUnitVector(mManipPart), bbox));

            updateSnapGuides(bbox);

            mFirstClickX = x;
            mFirstClickY = y;
            mIsFirstClick = true;

            mDragStartPointGlobal = new LLVector3d(box_corner_agent);
            mDragStartCenterGlobal = new LLVector3d(box_center_agent);
            LLVector3 far_corner_agent = bbox.localToAgent(unitVectorToLocalBBoxExtent(-1f * partToUnitVector(mManipPart), bbox));
            mDragFarHitGlobal = new LLVector3d(far_corner_agent);
            mDragPointGlobal = mDragStartPointGlobal;

            // we just started a drag, so save initial object positions, orientations, and scales
            // (the library: saveSelectedObjectTransform(SELECT_ACTION_TYPE_SCALE))
            mHost.Send(ToolName, "begin", ("part", (int)hit_part), ("uniform", getUniform()));
            // Route future Mouse messages here preemptively.  (Release on mouse up.)
            setMouseCapture(true);

            mHelpTextTimerStart = mHost.Now;
            sNumTimesHelpTextShown++;
            return true;
        }

        public override bool handleMouseUp(int x, int y, int mask)
        {
            // first, perform normal processing in case this was a quick-click
            handleHover(x, y, mask);

            if (hasMouseCapture())
            {
                // the library: sendUpdates(true, true, corner) for a face / corner part, adjustTexturesByScale(true,
                // getStretchTextures()), enableSilhouette(true), sendMultipleUpdate(mLastUpdateFlags),
                // saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK)
                mHost.Send(ToolName, "end", ("part", (int)mManipPart));

                mManipPart = EManipPart.LL_NO_PART;
            }
            setMouseCapture(false);       // LLManip::handleMouseUp
            return true;
        }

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
                    if ((mFirstClickX != x) || (mFirstClickY != y))
                    {
                        mIsFirstClick = false;
                    }

                    if (!mIsFirstClick)
                    {
                        drag(x, y);
                    }
                }
            }
            else
            {
                mSnapRegime = ESnapRegimes.SNAP_REGIME_NONE;
                // not dragging...
                highlightManipulators(x, y);
            }

            // Patch up textures, if possible: the library, after each drag action (adjustTexturesByScale(false, ...))

            // gViewerWindow->setCursor(UI_CURSOR_TOOLSCALE): the renderer's
            return true;
        }

        public override void highlightManipulators(int x, int y)
        {
            mHighlightedPart = EManipPart.LL_NO_PART;

            // If we have something selected, try to hit its manipulator handles.
            // Don't do this with nothing selected, as it kills the framerate.
            ManipBBox bbox = mObjectSelection.BBox;

            if (canAffectSelection())
            {
                LLVector3 min = bbox.getMinLocal();
                LLVector3 max = bbox.getMaxLocal();
                LLVector3 ctr = bbox.getCenterLocal();

                int numManips = 0;
                // corners
                mManipulatorVertices[numManips++] = new LLVector4(min.X, min.Y, min.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(min.X, min.Y, max.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(min.X, max.Y, min.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(min.X, max.Y, max.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(max.X, min.Y, min.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(max.X, min.Y, max.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(max.X, max.Y, min.Z, 1f);
                mManipulatorVertices[numManips++] = new LLVector4(max.X, max.Y, max.Z, 1f);

                // 1-D highlights are applicable iff one object is selected
                if (mObjectSelection.Count == 1)
                {
                    // face centers
                    mManipulatorVertices[numManips++] = new LLVector4(ctr.X, ctr.Y, max.Z, 1f);
                    mManipulatorVertices[numManips++] = new LLVector4(max.X, ctr.Y, ctr.Z, 1f);
                    mManipulatorVertices[numManips++] = new LLVector4(ctr.X, max.Y, ctr.Z, 1f);
                    mManipulatorVertices[numManips++] = new LLVector4(min.X, ctr.Y, ctr.Z, 1f);
                    mManipulatorVertices[numManips++] = new LLVector4(ctr.X, min.Y, ctr.Z, 1f);
                    mManipulatorVertices[numManips++] = new LLVector4(ctr.X, ctr.Y, min.Z, 1f);
                }

                mProjectedManipulators.Clear();

                for (int i = 0; i < numManips; i++)
                {
                    LLVector3 projectedVertex = project(mManipulatorVertices[i], bbox);

                    ManipulatorHandle projManipulator = new ManipulatorHandle(projectedVertex, MANIPULATOR_IDS[i],
                        (i < 7) ? EScaleManipulatorType.SCALE_MANIP_CORNER : EScaleManipulatorType.SCALE_MANIP_FACE);
                    mProjectedManipulators.Add(projManipulator);
                }
                // std::set<ManipulatorHandle*, compare_manipulators>: iterated in that order
                mProjectedManipulators.Sort(CompareManipulators);

                float half_width = (float)mHost.WorldViewWidthScaled / 2f;
                float half_height = (float)mHost.WorldViewHeightScaled / 2f;
                LLVector2 manip2d;
                LLVector2 mousePos = new LLVector2((float)x - half_width, (float)y - half_height);
                LLVector2 delta;

                mHighlightedPart = EManipPart.LL_NO_PART;

                foreach (ManipulatorHandle manipulator in mProjectedManipulators)
                {
                    {
                        manip2d = new LLVector2(manipulator.mPosition.X * half_width, manipulator.mPosition.Y * half_height);

                        delta = manip2d - mousePos;
                        if (delta.magVecSquared() < MAX_MANIP_SELECT_DISTANCE_SQUARED)
                        {
                            mHighlightedPart = manipulator.mManipID;

                            //LL_INFOS() << "Tried: " << mHighlightedPart << LL_ENDL;
                            break;
                        }
                    }
                }
            }

            for (int i = 0; i < NUM_MANIPULATORS; i++)
            {
                if (mHighlightedPart == MANIPULATOR_IDS[i])
                {
                    mManipulatorScales[i] = LLMathConst.lerp(mManipulatorScales[i], SELECTED_MANIPULATOR_SCALE, Smooth.getInterpolant(MANIPULATOR_SCALE_HALF_LIFE));
                }
                else
                {
                    mManipulatorScales[i] = LLMathConst.lerp(mManipulatorScales[i], 1f, Smooth.getInterpolant(MANIPULATOR_SCALE_HALF_LIFE));
                }
            }
        }

        // transform.initAll(1, bbox rotation, bbox position) * modelView * projMatrix (or, for the HUD, initRotTrans *
        // OGL_TO_CFR_ROTATION * window_scale); vertex * transform / w
        private LLVector3 project(LLVector4 v, ManipBBox bbox)
        {
            LLVector3 agent = (new LLVector3(v.X, v.Y, v.Z) * bbox.getRotation()) + bbox.getPositionAgent();
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                // HUD x (depth) -> -z, y (left) -> -x, z (up) -> y; window_scale (zoom_level / aspect, zoom_level, 0)
                float zoom_level = 2f * mObjectSelection.HudZoom;
                return new LLVector3(-agent.Y * zoom_level / mHost.CameraAspect, agent.Z * zoom_level, 0f);
            }
            return mHost.ProjectToNdc(agent);
        }

        private void renderFaces(ManipBBox bbox)
        {
            // Don't bother to render the drag handles for 1-D scaling if
            // more than one object is selected or if it is an attachment
            if (mObjectSelection.Count > 1)
            {
                return;
            }

            // This is a flattened representation of the box as render here
            //                                       .
            //              (+++)        (++-)      /|\t
            //                +------------+         | (texture coordinates)
            //                |            |         |
            //                |     1      |        (*) --->s
            //                |    +X      |
            //                |            |
            // (+++)     (+-+)|            |(+--)     (++-)        (+++)
            //   +------------+------------+------------+------------+
            //   |0          3|3          7|7          4|4          0|
            //   |     0      |     4      |     5      |     2      |
            //   |    +Z      |    -Y      |    -Z      |    +Y      |
            //   |            |            |            |            |
            //   |1          2|2          6|6          5|5          1|
            //   +------------+------------+------------+------------+
            // (-++)     (--+)|            |(---)     (-+-)        (-++)
            //                |     3      |
            //                |    -X      |
            //                |            |
            //                |            |
            //                +------------+
            //              (-++)        (-+-)

            LLColor4 highlight_color = new LLColor4(1f, 1f, 1f, 0.5f);
            LLColor4 normal_color = new LLColor4(1f, 1f, 1f, 0.3f);
            // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
            //LLColor4 x_highlight_color( 1.f, 0.2f, 0.2f, 1.0f);
            //LLColor4 x_normal_color(    0.6f, 0.f, 0.f, 0.4f);

            //LLColor4 y_highlight_color( 0.2f, 1.f, 0.2f, 1.0f);
            //LLColor4 y_normal_color(    0.f, 0.6f, 0.f, 0.4f);

            //LLColor4 z_highlight_color( 0.2f, 0.2f, 1.f, 1.0f);
            //LLColor4 z_normal_color(    0.f, 0.f, 0.6f, 0.4f);
            LLColor4 x_highlight_color = getUserEditColor(VX);
            LLColor4 x_normal_color = getUserEditColor(VX, 0.4f);

            LLColor4 y_highlight_color = getUserEditColor(VY);
            LLColor4 y_normal_color = getUserEditColor(VY, 0.4f);
            LLColor4 z_highlight_color = getUserEditColor(VZ);
            LLColor4 z_normal_color = getUserEditColor(VZ, 0.4f);
            // </FS:AR> [FIRE-36909]
            LLColor4 default_normal_color = new LLColor4(0.7f, 0.7f, 0.7f, 0.15f);

            LLVector3 min = bbox.getMinLocal();
            LLVector3 max = bbox.getMaxLocal();
            LLVector3 ctr = bbox.getCenterLocal();

            if (mManipPart == EManipPart.LL_NO_PART)
            {
                gGL.color4fv(default_normal_color);
                using (gGL.DepthTest(false))
                {
                    gGL.begin(ManipGL.Mode.TRIANGLE_STRIP);
                    {
                        gGL.vertex3f(min.X, max.Y, min.Z);
                        gGL.vertex3f(max.X, max.Y, min.Z);
                        gGL.vertex3f(min.X, min.Y, min.Z);
                        gGL.vertex3f(max.X, min.Y, min.Z);
                        gGL.vertex3f(max.X, min.Y, max.Z);
                        gGL.vertex3f(max.X, max.Y, min.Z);
                        gGL.vertex3f(max.X, max.Y, max.Z);
                        gGL.vertex3f(min.X, max.Y, min.Z);
                        gGL.vertex3f(min.X, max.Y, max.Z);
                        gGL.vertex3f(min.X, min.Y, min.Z);
                        gGL.vertex3f(min.X, min.Y, max.Z);
                        gGL.vertex3f(max.X, min.Y, max.Z);
                        gGL.vertex3f(min.X, max.Y, max.Z);
                        gGL.vertex3f(max.X, max.Y, max.Z);
                    }
                    gGL.end();
                }
            }

            // Find nearest vertex
            LLVector3 orientWRTHead = (bbox.getCenterAgent() - mHost.CameraOrigin) * ~bbox.getRotation(); // agentToLocalBasis
            int nearest =
                (orientWRTHead.X < 0.0f ? 1 : 0) +
                (orientWRTHead.Y < 0.0f ? 2 : 0) +
                (orientWRTHead.Z < 0.0f ? 4 : 0);

            // opposite faces on Linden cubes:
            // 0 & 5
            // 1 & 3
            // 2 & 4

            // Table of order to draw faces, based on nearest vertex
            {
                using (gGL.DepthTest(false))
                {
                    for (int i = 0; i < 6; i++)
                    {
                        int face = face_list[nearest, i];
                        switch (face)
                        {
                            case 0:
                                conditionalHighlight(EManipPart.LL_FACE_POSZ, z_highlight_color, z_normal_color);
                                renderAxisHandle(8, ctr, new LLVector3(ctr.X, ctr.Y, max.Z));
                                break;

                            case 1:
                                conditionalHighlight(EManipPart.LL_FACE_POSX, x_highlight_color, x_normal_color);
                                renderAxisHandle(9, ctr, new LLVector3(max.X, ctr.Y, ctr.Z));
                                break;

                            case 2:
                                conditionalHighlight(EManipPart.LL_FACE_POSY, y_highlight_color, y_normal_color);
                                renderAxisHandle(10, ctr, new LLVector3(ctr.X, max.Y, ctr.Z));
                                break;

                            case 3:
                                conditionalHighlight(EManipPart.LL_FACE_NEGX, x_highlight_color, x_normal_color);
                                renderAxisHandle(11, ctr, new LLVector3(min.X, ctr.Y, ctr.Z));
                                break;

                            case 4:
                                conditionalHighlight(EManipPart.LL_FACE_NEGY, y_highlight_color, y_normal_color);
                                renderAxisHandle(12, ctr, new LLVector3(ctr.X, min.Y, ctr.Z));
                                break;

                            case 5:
                                conditionalHighlight(EManipPart.LL_FACE_NEGZ, z_highlight_color, z_normal_color);
                                renderAxisHandle(13, ctr, new LLVector3(ctr.X, ctr.Y, min.Z));
                                break;
                        }
                    }
                }
            }
        }

        private static readonly int[,] face_list = {
            { 2,0,1, 4,5,3 }, // v6  F201 F453
            { 2,0,3, 4,5,1 }, // v7  F203 F451
            { 4,0,1, 2,5,3 }, // v5  F401 F253
            { 4,0,3, 2,5,1 }, // v4  F403 F251
            { 2,5,1, 4,0,3 }, // v2  F251 F403
            { 2,5,3, 4,0,1 }, // v3  F253 F401
            { 4,5,1, 2,0,3 }, // v1  F451 F203
            { 4,5,3, 2,0,1 }  // v0  F453 F201
        };

        private void renderCorners(ManipBBox bbox)
        {
            EManipPart part = EManipPart.LL_CORNER_NNN;

            float x_offset = bbox.getMinLocal().X;
            for (int i = 0; i < 2; i++)
            {
                float y_offset = bbox.getMinLocal().Y;
                for (int j = 0; j < 2; j++)
                {
                    float z_offset = bbox.getMinLocal().Z;
                    for (int k = 0; k < 2; k++)
                    {
                        conditionalHighlight(part);
                        renderBoxHandle(x_offset, y_offset, z_offset);
                        part++;

                        z_offset = bbox.getMaxLocal().Z;
                    }
                    y_offset = bbox.getMaxLocal().Y;
                }
                x_offset = bbox.getMaxLocal().X;
            }
        }

        private void renderBoxHandle(float x, float y, float z)
        {
            using (gGL.DepthTest(false))
            {
                //LLGLDisable gls_stencil(GL_STENCIL_TEST);

                gGL.pushMatrix();
                {
                    gGL.translatef(x, y, z);
                    gGL.scalef(mScaledBoxHandleSize, mScaledBoxHandleSize, mScaledBoxHandleSize);
                    renderUnitBox();
                }
                gGL.popMatrix();
            }
        }

        private void renderAxisHandle(int handle_index, LLVector3 start, LLVector3 end)
        {
            if (getShowAxes())
            {
                // Draws a single "jacks" style handle: a long, retangular box from start to end.
                LLVector3 offset_start = end - start;
                offset_start.normalize();
                offset_start = start + mBoxHandleSize[handle_index] * offset_start;

                LLVector3 delta = end - offset_start;
                LLVector3 pos = offset_start + 0.5f * delta;

                gGL.pushMatrix();
                {
                    gGL.translatef(pos.X, pos.Y, pos.Z);
                    gGL.scalef(
                        mBoxHandleSize[handle_index] + LLMathConst.llabs(delta.X),
                        mBoxHandleSize[handle_index] + LLMathConst.llabs(delta.Y),
                        mBoxHandleSize[handle_index] + LLMathConst.llabs(delta.Z));
                    renderUnitBox();
                }
                gGL.popMatrix();
            }
            else
            {
                renderBoxHandle(end.X, end.Y, end.Z);
            }
        }

        // General scale call
        private void drag(int x, int y)
        {
            if ((EManipPart.LL_FACE_MIN <= mManipPart)
                && (mManipPart <= EManipPart.LL_FACE_MAX))
            {
                dragFace(x, y);
            }
            else if ((EManipPart.LL_CORNER_MIN <= mManipPart)
                && (mManipPart <= EManipPart.LL_CORNER_MAX))
            {
                dragCorner(x, y);
            }

            // store changes to override updates; updateSelectionCenter(); gAgentCamera.clearFocusObject():
            // the library, after each "corner" / "face"
        }

        // Scale on three axis simultaneously
        private void dragCorner(int x, int y)
        {
            // Suppress scale if mouse hasn't moved.
            if (x == mLastMouseX && y == mLastMouseY)
            {
                return;
            }
            mLastMouseX = x;
            mLastMouseY = y;

            LLVector3 drag_start_point_agent = new LLVector3(mDragStartPointGlobal);
            LLVector3 drag_start_center_agent = new LLVector3(mDragStartCenterGlobal);

            LLVector3d drag_start_dir_d = mDragStartPointGlobal - mDragStartCenterGlobal;

            float s = 0;
            float t = 0;
            nearestPointOnLineFromMouse(x, y,
                                        drag_start_center_agent,
                                        drag_start_point_agent,
                                        ref s, ref t);

            if (s <= 0)  // we only care about intersections in front of the camera
            {
                return;
            }
            mDragPointGlobal = LLVector3d.lerp(mDragStartCenterGlobal, mDragStartPointGlobal, t);

            ManipBBox bbox = mObjectSelection.BBox;
            float scale_factor = 1f;
            float max_scale = partToMaxScale(mManipPart, bbox);
            float min_scale = partToMinScale(mManipPart, bbox);
            bool uniform = getUniform();

            // check for snapping
            getMousePointOnPlaneAgent(out LLVector3 mouse_on_plane1, x, y, mScaleCenter, mScalePlaneNormal1);
            mouse_on_plane1 -= mScaleCenter;

            getMousePointOnPlaneAgent(out LLVector3 mouse_on_plane2, x, y, mScaleCenter, mScalePlaneNormal2);
            mouse_on_plane2 -= mScaleCenter;

            LLVector3 projected_drag_pos1 = inverse_projected_vec(mScaleDir, LLVector3.orthogonal_component(mouse_on_plane1, mSnapGuideDir1));
            LLVector3 projected_drag_pos2 = inverse_projected_vec(mScaleDir, LLVector3.orthogonal_component(mouse_on_plane2, mSnapGuideDir2));

            bool snap_enabled = mObjectSelection.GetBOOL("SnapEnabled");
            if (snap_enabled && LLVector3.Dot(mouse_on_plane1 - projected_drag_pos1, mSnapGuideDir1) > mSnapRegimeOffset)
            {
                float drag_dist = LLVector3.Dot(mScaleDir, projected_drag_pos1); // Projecting the drag position allows for negative results, vs using the length which will result in a "reverse scaling" bug.

                float cur_subdivisions = LLMathConst.llclamp(getSubdivisionLevel(mScaleCenter + projected_drag_pos1, mScaleDir, mScaleSnapUnit1, (int)mTickPixelSpacing1), sGridMinSubdivisionLevel, sGridMaxSubdivisionLevel);
                float snap_dist = mScaleSnapUnit1 / (2f * cur_subdivisions);
                float relative_snap_dist = (drag_dist + snap_dist) % (mScaleSnapUnit1 / cur_subdivisions);

                mScaleSnappedValue = LLMathConst.llclamp((drag_dist - (relative_snap_dist - snap_dist)), min_scale, max_scale);
                scale_factor = mScaleSnappedValue / LLVector3.dist_vec(drag_start_point_agent, drag_start_center_agent);
                mScaleSnappedValue /= mScaleSnapUnit1 * 2f;
                mSnapRegime = ESnapRegimes.SNAP_REGIME_UPPER;

                if (!uniform)
                {
                    scale_factor *= 0.5f;
                }
            }
            else if (snap_enabled && LLVector3.Dot(mouse_on_plane2 - projected_drag_pos2, mSnapGuideDir2) > mSnapRegimeOffset)
            {
                float drag_dist = LLVector3.Dot(mScaleDir, projected_drag_pos2); // Projecting the drag position allows for negative results, vs using the length which will result in a "reverse scaling" bug.

                float cur_subdivisions = LLMathConst.llclamp(getSubdivisionLevel(mScaleCenter + projected_drag_pos2, mScaleDir, mScaleSnapUnit2, (int)mTickPixelSpacing2), sGridMinSubdivisionLevel, sGridMaxSubdivisionLevel);
                float snap_dist = mScaleSnapUnit2 / (2f * cur_subdivisions);
                float relative_snap_dist = (drag_dist + snap_dist) % (mScaleSnapUnit2 / cur_subdivisions);

                mScaleSnappedValue = LLMathConst.llclamp((drag_dist - (relative_snap_dist - snap_dist)), min_scale, max_scale);
                scale_factor = mScaleSnappedValue / LLVector3.dist_vec(drag_start_point_agent, drag_start_center_agent);
                mScaleSnappedValue /= mScaleSnapUnit2 * 2f;
                mSnapRegime = ESnapRegimes.SNAP_REGIME_LOWER;

                if (!uniform)
                {
                    scale_factor *= 0.5f;
                }
            }
            else
            {
                mSnapRegime = ESnapRegimes.SNAP_REGIME_NONE;
                scale_factor = t;
                if (!uniform)
                {
                    scale_factor = 0.5f + (scale_factor * 0.5f);
                }
            }

            // The rest (the region's and each object's max / min scale factors, the clamp, the root and child loops)
            // is the library's: cf_manip_scale.cpp dragCorner
            mHost.Send(ToolName, "corner",
                ("scale_factor", scale_factor),
                ("uniform", uniform),
                ("drag_center", new LLVector3(mDragStartCenterGlobal)),
                ("drag_far", new LLVector3(mDragFarHitGlobal)));
        }

        // Scale on a single axis
        private void dragFace(int x, int y)
        {
            // Suppress scale if mouse hasn't moved.
            if (x == mLastMouseX && y == mLastMouseY)
            {
                return;
            }

            mLastMouseX = x;
            mLastMouseY = y;

            LLVector3d drag_start_point_global = mDragStartPointGlobal;
            LLVector3d drag_start_center_global = mDragStartCenterGlobal;
            LLVector3 drag_start_point_agent = new LLVector3(drag_start_point_global);
            LLVector3 drag_start_center_agent = new LLVector3(drag_start_center_global);

            LLVector3d drag_start_dir_d = drag_start_point_global - drag_start_center_global;
            LLVector3 drag_start_dir_f = new LLVector3(drag_start_dir_d);

            ManipBBox bbox = mObjectSelection.BBox;

            float s = 0;
            float t = 0;

            nearestPointOnLineFromMouse(x,
                                y,
                                drag_start_center_agent,
                                drag_start_point_agent,
                                ref s, ref t);

            if (s <= 0)  // we only care about intersections in front of the camera
            {
                return;
            }

            LLVector3d drag_point_global = drag_start_center_global + t * drag_start_dir_d;
            LLVector3 part_dir_local = partToUnitVector(mManipPart);

            // check for snapping
            getMousePointOnPlaneAgent(out LLVector3 mouse_on_plane, x, y, mScaleCenter, mScalePlaneNormal1);

            LLVector3 mouse_on_scale_line = mScaleCenter + LLVector3.projected_vec(mouse_on_plane - mScaleCenter, mScaleDir);
            LLVector3 drag_delta = mouse_on_scale_line - drag_start_point_agent;
            float max_drag_dist = partToMaxScale(mManipPart, bbox);
            float min_drag_dist = partToMinScale(mManipPart, bbox);

            bool uniform = getUniform();
            if (uniform)
            {
                drag_delta *= 2f;
            }

            LLVector3 scale_center_to_mouse = mouse_on_plane - mScaleCenter;
            float dist_from_scale_line = LLVector3.dist_vec(scale_center_to_mouse, (mouse_on_scale_line - mScaleCenter));
            float dist_along_scale_line = LLVector3.Dot(scale_center_to_mouse, mScaleDir);

            bool snap_enabled = mObjectSelection.GetBOOL("SnapEnabled");

            if (snap_enabled && dist_from_scale_line > mSnapRegimeOffset)
            {
                mSnapRegime = ESnapRegimes.SNAP_REGIME_UPPER | ESnapRegimes.SNAP_REGIME_LOWER; // A face drag doesn't have split regimes.

                if (dist_along_scale_line > max_drag_dist)
                {
                    mScaleSnappedValue = max_drag_dist;

                    LLVector3 clamp_point = mScaleCenter + max_drag_dist * mScaleDir;
                    drag_delta = clamp_point - drag_start_point_agent;
                }
                else if (dist_along_scale_line < min_drag_dist)
                {
                    mScaleSnappedValue = min_drag_dist;

                    LLVector3 clamp_point = mScaleCenter + min_drag_dist * mScaleDir;
                    drag_delta = clamp_point - drag_start_point_agent;
                }
                else
                {
                    float drag_dist = LLVector3.Dot(scale_center_to_mouse, mScaleDir);
                    float cur_subdivisions = LLMathConst.llclamp(getSubdivisionLevel(mScaleCenter + mScaleDir * drag_dist, mScaleDir, mScaleSnapUnit1, (int)mTickPixelSpacing1), sGridMinSubdivisionLevel, sGridMaxSubdivisionLevel);
                    float snap_dist = mScaleSnapUnit1 / (2f * cur_subdivisions);
                    float relative_snap_dist = (drag_dist + snap_dist) % (mScaleSnapUnit1 / cur_subdivisions);
                    relative_snap_dist -= snap_dist;

                    //make sure that values that the scale is "snapped to"
                    //do not exceed/go under the applicable max/mins
                    //this causes the box to shift displacements ever so slightly
                    //although the "snap value" should go down to 0
                    //see Jira 1027
                    relative_snap_dist = LLMathConst.llclamp(relative_snap_dist,
                                                 drag_dist - max_drag_dist,
                                                 drag_dist - min_drag_dist);

                    mScaleSnappedValue = (drag_dist - relative_snap_dist) / (mScaleSnapUnit1 * 2f);

                    if (LLMathConst.llabs(relative_snap_dist) < snap_dist)
                    {
                        LLVector3 drag_correction = relative_snap_dist * mScaleDir;
                        if (uniform)
                        {
                            drag_correction *= 2f;
                        }

                        drag_delta -= drag_correction;
                    }
                }
            }
            else
            {
                mSnapRegime = ESnapRegimes.SNAP_REGIME_NONE;
            }

            LLVector3 dir_agent = default;
            if (part_dir_local.X != 0f)
            {
                dir_agent = LLVector3.x_axis * bbox.getRotation();   // localToAgentBasis
            }
            else if (part_dir_local.Y != 0f)
            {
                dir_agent = LLVector3.y_axis * bbox.getRotation();
            }
            else if (part_dir_local.Z != 0f)
            {
                dir_agent = LLVector3.z_axis * bbox.getRotation();
            }
            // stretchFace(...): the library's (cf_manip_scale.cpp)
            mHost.Send(ToolName, "face",
                ("drag_start", LLVector3.projected_vec(drag_start_dir_f, dir_agent) + drag_start_center_agent),
                ("drag_delta", LLVector3.projected_vec(drag_delta, dir_agent)),
                ("drag_start_center", drag_start_center_agent),
                ("uniform", uniform));

            mDragPointGlobal = drag_point_global;
        }

        private void renderGuidelinesPart(ManipBBox bbox)
        {
            LLVector3 guideline_start = bbox.getCenterLocal();

            LLVector3 guideline_end = unitVectorToLocalBBoxExtent(partToUnitVector(mManipPart), bbox);

            if (!getUniform())
            {
                guideline_start = unitVectorToLocalBBoxExtent(-partToUnitVector(mManipPart), bbox);
            }

            guideline_end -= guideline_start;
            guideline_end.normalize();
            guideline_end *= mObjectSelection.RegionWidth;   // LLWorld::getRegionWidthInMeters()
            guideline_end += guideline_start;

            {
                using (gGL.DepthTest(true))
                {
                    gl_line_3d(guideline_start, guideline_end, new LLColor4(1f, 1f, 1f, 0.5f));
                }
            }
            {
                using (gGL.DepthTest(false))
                {
                    gl_line_3d(guideline_start, guideline_end, new LLColor4(1f, 1f, 1f, 0.25f));
                }
            }
        }

        private void updateSnapGuides(ManipBBox bbox)
        {
            bool is_face = (EManipPart.LL_FACE_MIN <= mManipPart) && (mManipPart <= EManipPart.LL_FACE_MAX);
            bool is_corner = (EManipPart.LL_CORNER_MIN <= mManipPart) && (mManipPart <= EManipPart.LL_CORNER_MAX);
            if (!is_face && !is_corner)
            {
                return;
            }

            LLVector3 grid_scale = mObjectSelection.GridScale;

            bool uniform = getUniform();

            // getWorldViewWidthRaw(): the scaled width times the UI scale
            float world_view_width_raw = mHost.WorldViewWidthScaled * mHost.UiScale;

            LLVector3 box_corner_agent = bbox.localToAgent(unitVectorToLocalBBoxExtent(partToUnitVector(mManipPart), bbox));
            mScaleCenter = uniform ? bbox.getCenterAgent() : bbox.localToAgent(unitVectorToLocalBBoxExtent(-1f * partToUnitVector(mManipPart), bbox));
            mScaleDir = box_corner_agent - mScaleCenter;
            mScaleDir.normalize();

            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                mSnapRegimeOffset = SNAP_GUIDE_SCREEN_OFFSET / mObjectSelection.HudZoom;
            }
            else
            {
                float object_distance = LLVector3.dist_vec(box_corner_agent, mHost.CameraOrigin);
                mSnapRegimeOffset = (SNAP_GUIDE_SCREEN_OFFSET * world_view_width_raw * object_distance) / mHost.PixelMeterRatio;
            }
            LLVector3 cam_at_axis;
            float snap_guide_length;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                cam_at_axis = new LLVector3(1f, 0f, 0f);
                snap_guide_length = SNAP_GUIDE_SCREEN_LENGTH / mObjectSelection.HudZoom;
            }
            else
            {
                cam_at_axis = mHost.CameraAtAxis;
                float manipulator_distance = LLVector3.dist_vec(box_corner_agent, mHost.CameraOrigin);
                snap_guide_length = (SNAP_GUIDE_SCREEN_LENGTH * world_view_width_raw * manipulator_distance) / mHost.PixelMeterRatio;
            }

            mSnapGuideLength = snap_guide_length / LLMathConst.llmax(0.1f, (LLMathConst.llmin(LLVector3.Dot(mSnapGuideDir1, cam_at_axis), LLVector3.Dot(mSnapGuideDir2, cam_at_axis))));

            LLVector3 off_axis_dir = LLVector3.Cross(mScaleDir, cam_at_axis);
            off_axis_dir.normalize();

            if (is_face)
            {
                LLVector3 bbox_relative_cam_dir = off_axis_dir * ~bbox.getRotation();
                bbox_relative_cam_dir.abs();
                if (bbox_relative_cam_dir.X > bbox_relative_cam_dir.Y && bbox_relative_cam_dir.X > bbox_relative_cam_dir.Z)
                {
                    mSnapGuideDir1 = LLVector3.x_axis * bbox.getRotation();
                }
                else if (bbox_relative_cam_dir.Y > bbox_relative_cam_dir.Z)
                {
                    mSnapGuideDir1 = LLVector3.y_axis * bbox.getRotation();
                }
                else
                {
                    mSnapGuideDir1 = LLVector3.z_axis * bbox.getRotation();
                }

                LLVector3 scale_snap = grid_scale;
                scale_snap.scaleVec(partToUnitVector(mManipPart));
                mScaleSnapUnit1 = scale_snap.length();
                mScaleSnapUnit2 = mScaleSnapUnit1;
                mSnapGuideDir1 *= LLVector3.Dot(mSnapGuideDir1, mHost.CameraUpAxis) > 0f ? 1f : -1f;
                mSnapGuideDir2 = mSnapGuideDir1 * -1f;
                mSnapDir1 = mScaleDir;
                mSnapDir2 = mScaleDir;
            }
            else if (is_corner)
            {
                LLVector3 local_camera_dir;
                if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
                {
                    local_camera_dir = new LLVector3(-1f, 0f, 0f) * ~bbox.getRotation();
                }
                else
                {
                    local_camera_dir = (mHost.CameraOrigin - box_corner_agent) * ~bbox.getRotation();
                    local_camera_dir.normalize();
                }

                LLVector3 axis_flip = default;
                switch (mManipPart)
                {
                    case EManipPart.LL_CORNER_NNN:
                        axis_flip.setVec(1f, 1f, 1f);
                        break;
                    case EManipPart.LL_CORNER_NNP:
                        axis_flip.setVec(1f, 1f, -1f);
                        break;
                    case EManipPart.LL_CORNER_NPN:
                        axis_flip.setVec(1f, -1f, 1f);
                        break;
                    case EManipPart.LL_CORNER_NPP:
                        axis_flip.setVec(1f, -1f, -1f);
                        break;
                    case EManipPart.LL_CORNER_PNN:
                        axis_flip.setVec(-1f, 1f, 1f);
                        break;
                    case EManipPart.LL_CORNER_PNP:
                        axis_flip.setVec(-1f, 1f, -1f);
                        break;
                    case EManipPart.LL_CORNER_PPN:
                        axis_flip.setVec(-1f, -1f, 1f);
                        break;
                    case EManipPart.LL_CORNER_PPP:
                        axis_flip.setVec(-1f, -1f, -1f);
                        break;
                    default:
                        break;
                }

                // account for which side of the object the camera is located and negate appropriate axes
                local_camera_dir.scaleVec(axis_flip);

                // normalize to object scale
                LLVector3 bbox_extent = bbox.getExtentLocal();
                local_camera_dir.scaleVec(new LLVector3(1f / bbox_extent.X, 1f / bbox_extent.Y, 1f / bbox_extent.Z));

                int scale_face = -1;

                if ((local_camera_dir.X > 0f) == (local_camera_dir.Y > 0f))
                {
                    if ((local_camera_dir.Z > 0f) == (local_camera_dir.Y > 0f))
                    {
                        LLVector3 local_camera_dir_abs = local_camera_dir;
                        local_camera_dir_abs.abs();
                        // all neighboring faces of bbox are pointing towards camera or away from camera
                        // use largest magnitude face for snap guides
                        if (local_camera_dir_abs.X > local_camera_dir_abs.Y)
                        {
                            if (local_camera_dir_abs.X > local_camera_dir_abs.Z)
                            {
                                scale_face = VX;
                            }
                            else
                            {
                                scale_face = VZ;
                            }
                        }
                        else // y > x
                        {
                            if (local_camera_dir_abs.Y > local_camera_dir_abs.Z)
                            {
                                scale_face = VY;
                            }
                            else
                            {
                                scale_face = VZ;
                            }
                        }
                    }
                    else
                    {
                        // z axis facing opposite direction from x and y relative to camera, use x and y for snap guides
                        scale_face = VZ;
                    }
                }
                else // x and y axes are facing in opposite directions relative to camera
                {
                    if ((local_camera_dir.Z > 0f) == (local_camera_dir.Y > 0f))
                    {
                        // x axis facing opposite direction from y and z relative to camera, use y and z for snap guides
                        scale_face = VX;
                    }
                    else
                    {
                        // y axis facing opposite direction from x and z relative to camera, use x and z for snap guides
                        scale_face = VY;
                    }
                }

                switch (scale_face)
                {
                    case VX:
                        // x axis face being scaled, use y and z for snap guides
                        mSnapGuideDir1 = LLVector3.y_axis.scaledVec(axis_flip);
                        mScaleSnapUnit1 = grid_scale.Z;
                        mSnapGuideDir2 = LLVector3.z_axis.scaledVec(axis_flip);
                        mScaleSnapUnit2 = grid_scale.Y;
                        break;
                    case VY:
                        // y axis facing being scaled, use x and z for snap guides
                        mSnapGuideDir1 = LLVector3.x_axis.scaledVec(axis_flip);
                        mScaleSnapUnit1 = grid_scale.Z;
                        mSnapGuideDir2 = LLVector3.z_axis.scaledVec(axis_flip);
                        mScaleSnapUnit2 = grid_scale.X;
                        break;
                    case VZ:
                        // z axis facing being scaled, use x and y for snap guides
                        mSnapGuideDir1 = LLVector3.x_axis.scaledVec(axis_flip);
                        mScaleSnapUnit1 = grid_scale.Y;
                        mSnapGuideDir2 = LLVector3.y_axis.scaledVec(axis_flip);
                        mScaleSnapUnit2 = grid_scale.X;
                        break;
                    default:
                        mSnapGuideDir1 = LLVector3.zero;
                        mScaleSnapUnit1 = 0f;

                        mSnapGuideDir2 = LLVector3.zero;
                        mScaleSnapUnit2 = 0f;
                        break;
                }

                mSnapGuideDir1.rotVec(bbox.getRotation());
                mSnapGuideDir2.rotVec(bbox.getRotation());
                mSnapDir1 = -1f * mSnapGuideDir2;
                mSnapDir2 = -1f * mSnapGuideDir1;
            }

            mScalePlaneNormal1 = LLVector3.Cross(mSnapGuideDir1, mScaleDir);
            mScalePlaneNormal1.normalize();

            mScalePlaneNormal2 = LLVector3.Cross(mSnapGuideDir2, mScaleDir);
            mScalePlaneNormal2.normalize();

            mScaleSnapUnit1 = mScaleSnapUnit1 / LLVector3.Dot(mSnapDir1, mScaleDir);
            mScaleSnapUnit2 = mScaleSnapUnit2 / LLVector3.Dot(mSnapDir2, mScaleDir);

            mTickPixelSpacing1 = (float)LLMathConst.ll_round((float)MIN_DIVISION_PIXEL_WIDTH / LLVector3.Cross(mScaleDir, mSnapGuideDir1).length());
            mTickPixelSpacing2 = (float)LLMathConst.ll_round((float)MIN_DIVISION_PIXEL_WIDTH / LLVector3.Cross(mScaleDir, mSnapGuideDir2).length());

            if (uniform)
            {
                mScaleSnapUnit1 *= 0.5f;
                mScaleSnapUnit2 *= 0.5f;
            }
        }

        private void renderSnapGuides(ManipBBox bbox)
        {
            if (!mObjectSelection.GetBOOL("SnapEnabled"))
            {
                return;
            }

            float grid_alpha = mObjectSelection.GetF32("GridOpacity", 0.7f);

            float max_point_on_scale_line = partToMaxScale(mManipPart, bbox);
            LLVector3 drag_point = new LLVector3(mDragPointGlobal);

            updateGridSettings();

            int pass;
            for (pass = 0; pass < 3; pass++)
            {
                LLColor4 tick_color = setupSnapGuideRenderPass(pass);

                gGL.begin(ManipGL.Mode.LINES);
                LLVector3 line_mid = mScaleCenter + (mScaleSnappedValue * mScaleDir) + (mSnapGuideDir1 * mSnapRegimeOffset);
                LLVector3 line_start = line_mid - (mScaleDir * (LLMathConst.llmin(mScaleSnappedValue, mSnapGuideLength * 0.5f)));
                LLVector3 line_end = line_mid + (mScaleDir * LLMathConst.llmin(max_point_on_scale_line - mScaleSnappedValue, mSnapGuideLength * 0.5f));

                gGL.color4f(tick_color.R, tick_color.G, tick_color.B, tick_color.A * 0.1f);
                gGL.vertex3fv(line_start);
                gGL.color4fv(tick_color);
                gGL.vertex3fv(line_mid);
                gGL.vertex3fv(line_mid);
                gGL.color4f(tick_color.R, tick_color.G, tick_color.B, tick_color.A * 0.1f);
                gGL.vertex3fv(line_end);

                line_mid = mScaleCenter + (mScaleSnappedValue * mScaleDir) + (mSnapGuideDir2 * mSnapRegimeOffset);
                line_start = line_mid - (mScaleDir * (LLMathConst.llmin(mScaleSnappedValue, mSnapGuideLength * 0.5f)));
                line_end = line_mid + (mScaleDir * LLMathConst.llmin(max_point_on_scale_line - mScaleSnappedValue, mSnapGuideLength * 0.5f));
                gGL.vertex3fv(line_start);
                gGL.color4fv(tick_color);
                gGL.vertex3fv(line_mid);
                gGL.vertex3fv(line_mid);
                gGL.color4f(tick_color.R, tick_color.G, tick_color.B, tick_color.A * 0.1f);
                gGL.vertex3fv(line_end);
                gGL.end();
            }
            gGL.ShadowViewport = false;

            {
                using (gGL.DepthTest(false))
                {
                    float dist_grid_axis = LLMathConst.llmax(0f, LLVector3.Dot(drag_point - mScaleCenter, mScaleDir));

                    float smallest_subdivision1 = mScaleSnapUnit1 / sGridMaxSubdivisionLevel;
                    float smallest_subdivision2 = mScaleSnapUnit2 / sGridMaxSubdivisionLevel;

                    float dist_scale_units_1 = dist_grid_axis / smallest_subdivision1;
                    float dist_scale_units_2 = dist_grid_axis / smallest_subdivision2;

                    // find distance to nearest smallest grid unit
                    float grid_multiple1 = (float)LLMathConst.llfloor(dist_scale_units_1);
                    float grid_multiple2 = (float)LLMathConst.llfloor(dist_scale_units_2);
                    float grid_offset1 = dist_grid_axis % smallest_subdivision1;
                    float grid_offset2 = dist_grid_axis % smallest_subdivision2;

                    // how many smallest grid units are we away from largest grid scale?
                    int sub_div_offset_1 = LLMathConst.ll_round(((dist_grid_axis - grid_offset1) % (mScaleSnapUnit1 / sGridMinSubdivisionLevel)) / smallest_subdivision1);
                    int sub_div_offset_2 = LLMathConst.ll_round(((dist_grid_axis - grid_offset2) % (mScaleSnapUnit2 / sGridMinSubdivisionLevel)) / smallest_subdivision2);

                    int num_ticks_per_side1 = Math.Max(1, lltrunc(0.5f * mSnapGuideLength / smallest_subdivision1));
                    int num_ticks_per_side2 = Math.Max(1, lltrunc(0.5f * mSnapGuideLength / smallest_subdivision2));
                    int ticks_from_scale_center_1 = lltrunc(dist_scale_units_1);
                    int ticks_from_scale_center_2 = lltrunc(dist_scale_units_2);
                    int max_ticks1 = llceil(max_point_on_scale_line / smallest_subdivision1 - dist_scale_units_1);
                    int max_ticks2 = llceil(max_point_on_scale_line / smallest_subdivision2 - dist_scale_units_2);
                    int start_tick = 0;
                    int stop_tick = 0;

                    if (mSnapRegime != ESnapRegimes.SNAP_REGIME_NONE)
                    {
                        // draw snap guide line
                        gGL.begin(ManipGL.Mode.LINES);
                        LLVector3 snap_line_center = bbox.localToAgent(unitVectorToLocalBBoxExtent(partToUnitVector(mManipPart), bbox));

                        LLVector3 snap_line_start = snap_line_center + (mSnapGuideDir1 * mSnapRegimeOffset);
                        LLVector3 snap_line_end = snap_line_center + (mSnapGuideDir2 * mSnapRegimeOffset);

                        gGL.color4f(1f, 1f, 1f, grid_alpha);
                        gGL.vertex3fv(snap_line_start);
                        gGL.vertex3fv(snap_line_center);
                        gGL.vertex3fv(snap_line_center);
                        gGL.vertex3fv(snap_line_end);
                        gGL.end();

                        // draw snap guide arrow
                        gGL.begin(ManipGL.Mode.TRIANGLES);
                        {
                            //gGLSNoCullFaces.set();
                            gGL.color4f(1f, 1f, 1f, grid_alpha);

                            LLVector3 arrow_dir;
                            LLVector3 arrow_span = mScaleDir;

                            arrow_dir = snap_line_start - snap_line_center;
                            arrow_dir.normalize();
                            gGL.vertex3fv(snap_line_start + arrow_dir * mSnapRegimeOffset * 0.1f);
                            gGL.vertex3fv(snap_line_start + arrow_span * mSnapRegimeOffset * 0.1f);
                            gGL.vertex3fv(snap_line_start - arrow_span * mSnapRegimeOffset * 0.1f);

                            arrow_dir = snap_line_end - snap_line_center;
                            arrow_dir.normalize();
                            gGL.vertex3fv(snap_line_end + arrow_dir * mSnapRegimeOffset * 0.1f);
                            gGL.vertex3fv(snap_line_end + arrow_span * mSnapRegimeOffset * 0.1f);
                            gGL.vertex3fv(snap_line_end - arrow_span * mSnapRegimeOffset * 0.1f);
                        }
                        gGL.end();
                    }

                    LLVector2 screen_translate_axis = new LLVector2(LLMathConst.llabs(LLVector3.Dot(mScaleDir, mHost.CameraLeftAxis)), LLMathConst.llabs(LLVector3.Dot(mScaleDir, mHost.CameraUpAxis)));
                    screen_translate_axis.normVec();

                    int tick_label_spacing = LLMathConst.ll_round(screen_translate_axis * sTickLabelSpacing);

                    for (pass = 0; pass < 3; pass++)
                    {
                        LLColor4 tick_color = setupSnapGuideRenderPass(pass);

                        start_tick = -(Math.Min(ticks_from_scale_center_1, num_ticks_per_side1));
                        stop_tick = Math.Min(max_ticks1, num_ticks_per_side1);

                        gGL.begin(ManipGL.Mode.LINES);
                        // draw first row of ticks
                        for (int i = start_tick; i <= stop_tick; i++)
                        {
                            float alpha = (1f - (1f * ((float)Math.Abs(i) / (float)num_ticks_per_side1)));
                            LLVector3 tick_pos = mScaleCenter + (mScaleDir * (grid_multiple1 + i) * smallest_subdivision1);

                            //No need check this condition to prevent tick position scaling (FIX MAINT-5207/5208)
                            //F32 cur_subdivisions = llclamp(getSubdivisionLevel(tick_pos, mScaleDir, mScaleSnapUnit1, mTickPixelSpacing1), sGridMinSubdivisionLevel, sGridMaxSubdivisionLevel);
                            /*if (fmodf((F32)(i + sub_div_offset_1), (sGridMaxSubdivisionLevel / cur_subdivisions)) != 0.f)
                            {
                                continue;
                            }*/

                            float tick_scale = 1f;
                            for (float division_level = sGridMaxSubdivisionLevel; division_level >= sGridMinSubdivisionLevel; division_level /= 2f)
                            {
                                if (((float)(i + sub_div_offset_1) % division_level) == 0f)
                                {
                                    break;
                                }
                                tick_scale *= 0.7f;
                            }

                            gGL.color4f(tick_color.R, tick_color.G, tick_color.B, tick_color.A * alpha);
                            LLVector3 tick_start = tick_pos + (mSnapGuideDir1 * mSnapRegimeOffset);
                            LLVector3 tick_end = tick_start + (mSnapGuideDir1 * mSnapRegimeOffset * tick_scale);
                            gGL.vertex3fv(tick_start);
                            gGL.vertex3fv(tick_end);
                        }

                        // draw opposite row of ticks
                        start_tick = -(Math.Min(ticks_from_scale_center_2, num_ticks_per_side2));
                        stop_tick = Math.Min(max_ticks2, num_ticks_per_side2);

                        for (int i = start_tick; i <= stop_tick; i++)
                        {
                            float alpha = (1f - (1f * ((float)Math.Abs(i) / (float)num_ticks_per_side2)));
                            LLVector3 tick_pos = mScaleCenter + (mScaleDir * (grid_multiple2 + i) * smallest_subdivision2);

                            //No need check this condition to prevent tick position scaling (FIX MAINT-5207/5208)
                            //F32 cur_subdivisions = llclamp(getSubdivisionLevel(tick_pos, mScaleDir, mScaleSnapUnit2, mTickPixelSpacing2), sGridMinSubdivisionLevel, sGridMaxSubdivisionLevel);
                            /*if (fmodf((F32)(i + sub_div_offset_2), (sGridMaxSubdivisionLevel / cur_subdivisions)) != 0.f)
                            {
                                continue;
                            }*/

                            float tick_scale = 1f;
                            for (float division_level = sGridMaxSubdivisionLevel; division_level >= sGridMinSubdivisionLevel; division_level /= 2f)
                            {
                                if (((float)(i + sub_div_offset_2) % division_level) == 0f)
                                {
                                    break;
                                }
                                tick_scale *= 0.7f;
                            }

                            gGL.color4f(tick_color.R, tick_color.G, tick_color.B, tick_color.A * alpha);
                            LLVector3 tick_start = tick_pos + (mSnapGuideDir2 * mSnapRegimeOffset);
                            LLVector3 tick_end = tick_start + (mSnapGuideDir2 * mSnapRegimeOffset * tick_scale);
                            gGL.vertex3fv(tick_start);
                            gGL.vertex3fv(tick_end);
                        }
                        gGL.end();
                    }
                    gGL.ShadowViewport = false;

                    // render upper tick labels
                    start_tick = -(Math.Min(ticks_from_scale_center_1, num_ticks_per_side1));
                    stop_tick = Math.Min(max_ticks1, num_ticks_per_side1);

                    float grid_resolution = mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD ? 0.25f : LLMathConst.llmax(mObjectSelection.GetF32("GridResolution", 0.5f), 0.001f);
                    int label_sub_div_offset_1 = LLMathConst.ll_round(((dist_grid_axis - grid_offset1) % (mScaleSnapUnit1 * 32f)) / smallest_subdivision1);
                    int label_sub_div_offset_2 = LLMathConst.ll_round(((dist_grid_axis - grid_offset2) % (mScaleSnapUnit2 * 32f)) / smallest_subdivision2);

                    for (int i = start_tick; i <= stop_tick; i++)
                    {
                        float tick_scale = 1f;
                        float alpha = grid_alpha * (1f - (0.5f * ((float)Math.Abs(i) / (float)num_ticks_per_side1)));
                        LLVector3 tick_pos = mScaleCenter + (mScaleDir * (grid_multiple1 + i) * smallest_subdivision1);

                        for (float division_level = sGridMaxSubdivisionLevel; division_level >= sGridMinSubdivisionLevel; division_level /= 2f)
                        {
                            if (((float)(i + label_sub_div_offset_1) % division_level) == 0f)
                            {
                                break;
                            }
                            tick_scale *= 0.7f;
                        }

                        if (((float)(i + label_sub_div_offset_1) % (sGridMaxSubdivisionLevel / LLMathConst.llmin(sGridMaxSubdivisionLevel, getSubdivisionLevel(tick_pos, mScaleDir, mScaleSnapUnit1, tick_label_spacing)))) == 0f)
                        {
                            LLVector3 text_origin = tick_pos + (mSnapGuideDir1 * mSnapRegimeOffset * (1f + tick_scale));

                            EGridMode grid_mode = mObjectSelection.GridMode;
                            float tick_value;
                            if (grid_mode == EGridMode.GRID_MODE_WORLD)
                            {
                                tick_value = (grid_multiple1 + i) / (sGridMaxSubdivisionLevel / grid_resolution);
                            }
                            else
                            {
                                tick_value = (grid_multiple1 + i) / (2f * sGridMaxSubdivisionLevel);
                            }

                            float text_highlight = 0.8f;

                            // Highlight this text if the tick value matches the snapped to value, and if either the second set of ticks isn't going to be shown or cursor is in the first snap regime.
                            if (is_approx_equal(tick_value, mScaleSnappedValue) && (mScaleSnapUnit2 == mScaleSnapUnit1 || (mSnapRegime & ESnapRegimes.SNAP_REGIME_UPPER) != 0))
                            {
                                text_highlight = 1f;
                            }

                            renderTickValue(text_origin, tick_value, grid_mode == EGridMode.GRID_MODE_WORLD ? "m" : "x", new LLColor4(text_highlight, text_highlight, text_highlight, alpha));
                        }
                    }

                    // label ticks on opposite side, only can happen in scaling modes that effect more than one axis and when the object's axis don't have the same scale.  A differing scale indicates both conditions.
                    if (mScaleSnapUnit2 != mScaleSnapUnit1)
                    {
                        start_tick = -(Math.Min(ticks_from_scale_center_2, num_ticks_per_side2));
                        stop_tick = Math.Min(max_ticks2, num_ticks_per_side2);
                        for (int i = start_tick; i <= stop_tick; i++)
                        {
                            float tick_scale = 1f;
                            float alpha = grid_alpha * (1f - (0.5f * ((float)Math.Abs(i) / (float)num_ticks_per_side2)));
                            LLVector3 tick_pos = mScaleCenter + (mScaleDir * (grid_multiple2 + i) * smallest_subdivision2);

                            for (float division_level = sGridMaxSubdivisionLevel; division_level >= sGridMinSubdivisionLevel; division_level /= 2f)
                            {
                                if (((float)(i + label_sub_div_offset_2) % division_level) == 0f)
                                {
                                    break;
                                }
                                tick_scale *= 0.7f;
                            }

                            if (((float)(i + label_sub_div_offset_2) % (sGridMaxSubdivisionLevel / LLMathConst.llmin(sGridMaxSubdivisionLevel, getSubdivisionLevel(tick_pos, mScaleDir, mScaleSnapUnit2, tick_label_spacing)))) == 0f)
                            {
                                LLVector3 text_origin = tick_pos + (mSnapGuideDir2 * mSnapRegimeOffset * (1f + tick_scale));

                                EGridMode grid_mode = mObjectSelection.GridMode;
                                float tick_value;
                                if (grid_mode == EGridMode.GRID_MODE_WORLD)
                                {
                                    tick_value = (grid_multiple2 + i) / (sGridMaxSubdivisionLevel / grid_resolution);
                                }
                                else
                                {
                                    tick_value = (grid_multiple2 + i) / (2f * sGridMaxSubdivisionLevel);
                                }

                                float text_highlight = 0.8f;

                                if (is_approx_equal(tick_value, mScaleSnappedValue) && (mSnapRegime & ESnapRegimes.SNAP_REGIME_LOWER) != 0)
                                {
                                    text_highlight = 1f;
                                }

                                renderTickValue(text_origin, tick_value, grid_mode == EGridMode.GRID_MODE_WORLD ? "m" : "x", new LLColor4(text_highlight, text_highlight, text_highlight, alpha));
                            }
                        }
                    }

                    // render help text
                    if (mObjectSelection.SelectType != ESelectType.SELECT_TYPE_HUD)
                    {
                        if (helpTextElapsed() < sHelpTextVisibleTime + sHelpTextFadeTime && sNumTimesHelpTextShown < sMaxTimesShowHelpText)
                        {
                            LLVector3 selection_center_start = mObjectSelection.SavedBBox.getCenterAgent();

                            LLVector3 offset_dir;
                            if (LLVector3.Dot(mSnapGuideDir1, mHost.CameraAtAxis) > LLVector3.Dot(mSnapGuideDir2, mHost.CameraAtAxis))
                            {
                                offset_dir = mSnapGuideDir2;
                            }
                            else
                            {
                                offset_dir = mSnapGuideDir1;
                            }

                            LLVector3 help_text_pos = selection_center_start + (mSnapRegimeOffset * 5f * offset_dir);

                            string help_text = mObjectSelection.GetString("manip_hint1");
                            LLColor4 help_text_color = LLColor4.white;
                            help_text_color.A = LLMathConst.clamp_rescale(helpTextElapsed(), sHelpTextVisibleTime, sHelpTextVisibleTime + sHelpTextFadeTime, grid_alpha, 0f);
                            gGL.hudText(help_text, help_text_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, help_text_color, false);
                            help_text = mObjectSelection.GetString("manip_hint2");
                            help_text_pos -= mHost.CameraUpAxis * mSnapRegimeOffset * 0.4f;
                            gGL.hudText(help_text, help_text_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, help_text_color, false);
                        }
                    }
                }
            }
        }

        // Returns unit vector in direction of part of an origin-centered cube
        private LLVector3 partToUnitVector(EManipPart part)
        {
            if ((EManipPart.LL_FACE_MIN <= part) && (part <= EManipPart.LL_FACE_MAX))
            {
                return faceToUnitVector(part);
            }
            else if ((EManipPart.LL_CORNER_MIN <= part) && (part <= EManipPart.LL_CORNER_MAX))
            {
                return cornerToUnitVector(part);
            }
            else if ((EManipPart.LL_EDGE_MIN <= part) && (part <= EManipPart.LL_EDGE_MAX))
            {
                return edgeToUnitVector(part);
            }
            return new LLVector3();
        }

        // Returns unit vector in direction of face of an origin-centered cube
        private LLVector3 faceToUnitVector(EManipPart part)
        {
            LLVector3 vec = default;
            switch (part)
            {
                case EManipPart.LL_FACE_POSX:
                    vec.setVec(1f, 0f, 0f);
                    break;
                case EManipPart.LL_FACE_NEGX:
                    vec.setVec(-1f, 0f, 0f);
                    break;
                case EManipPart.LL_FACE_POSY:
                    vec.setVec(0f, 1f, 0f);
                    break;
                case EManipPart.LL_FACE_NEGY:
                    vec.setVec(0f, -1f, 0f);
                    break;
                case EManipPart.LL_FACE_POSZ:
                    vec.setVec(0f, 0f, 1f);
                    break;
                case EManipPart.LL_FACE_NEGZ:
                    vec.setVec(0f, 0f, -1f);
                    break;
                default:
                    vec.clearVec();
                    break;
            }

            return vec;
        }

        // Returns unit vector in direction of corner of an origin-centered cube
        private LLVector3 cornerToUnitVector(EManipPart part)
        {
            LLVector3 vec = default;
            switch (part)
            {
                case EManipPart.LL_CORNER_NNN:
                    vec.setVec(-OO_SQRT3, -OO_SQRT3, -OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_NNP:
                    vec.setVec(-OO_SQRT3, -OO_SQRT3, OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_NPN:
                    vec.setVec(-OO_SQRT3, OO_SQRT3, -OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_NPP:
                    vec.setVec(-OO_SQRT3, OO_SQRT3, OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_PNN:
                    vec.setVec(OO_SQRT3, -OO_SQRT3, -OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_PNP:
                    vec.setVec(OO_SQRT3, -OO_SQRT3, OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_PPN:
                    vec.setVec(OO_SQRT3, OO_SQRT3, -OO_SQRT3);
                    break;
                case EManipPart.LL_CORNER_PPP:
                    vec.setVec(OO_SQRT3, OO_SQRT3, OO_SQRT3);
                    break;
                default:
                    vec.clearVec();
                    break;
            }

            return vec;
        }

        // Returns unit vector in direction of edge of an origin-centered cube
        private LLVector3 edgeToUnitVector(EManipPart part_in)
        {
            int part = (int)part_in - (int)EManipPart.LL_EDGE_MIN;
            int rotation = part >> 2;               // Edge between which faces: 0 => XY, 1 => YZ, 2 => ZX
            LLVector3 v = default;
            SetComponent(ref v, rotation, (part & 1) != 0 ? LLMathConst.F_SQRT2 : -LLMathConst.F_SQRT2);
            SetComponent(ref v, (rotation + 1) % 3, (part & 2) != 0 ? LLMathConst.F_SQRT2 : -LLMathConst.F_SQRT2);
            // v.mV[(rotation+2) % 3] defaults to 0.
            return v;
        }

        // Non-linear scale of origin-centered unit cube to non-origin-centered, non-symetrical bounding box
        private LLVector3 unitVectorToLocalBBoxExtent(LLVector3 v, ManipBBox bbox)
        {
            LLVector3 min = bbox.getMinLocal();
            LLVector3 max = bbox.getMaxLocal();
            LLVector3 ctr = bbox.getCenterLocal();

            return new LLVector3(
                v.X != 0f ? (v.X > 0 ? max.X : min.X) : ctr.X,
                v.Y != 0f ? (v.Y > 0 ? max.Y : min.Y) : ctr.Y,
                v.Z != 0f ? (v.Z > 0 ? max.Z : min.Z) : ctr.Z);
        }

        /// <summary>get_default_max_prim_scale() (non-flora), as the library publishes it.</summary>
        private float get_default_max_prim_scale() =>
            (float)ManipState.ExtraNumber(mObjectSelection.ScaleExtras, "max_prim_scale", 64.0);

        /// <summary>LLWorld::getRegionMinPrimScale(), as the library publishes it.</summary>
        private float getRegionMinPrimScale() =>
            (float)ManipState.ExtraNumber(mObjectSelection.ScaleExtras, "min_prim_scale", 0.01);

        // returns max allowable scale along a given stretch axis
        private float partToMaxScale(EManipPart part, ManipBBox bbox)
        {
            float max_scale_factor = 0f;
            LLVector3 bbox_extents = unitVectorToLocalBBoxExtent(partToUnitVector(part), bbox);
            bbox_extents.abs();
            float max_extent = 0f;
            for (int i = VX; i <= VZ; i++)
            {
                if (Component(bbox_extents, i) > max_extent)
                {
                    max_extent = Component(bbox_extents, i);
                }
            }
            max_scale_factor = bbox_extents.length() * get_default_max_prim_scale() / max_extent;

            if (getUniform())
            {
                max_scale_factor *= 0.5f;
            }

            return max_scale_factor;
        }

        // returns min allowable scale along a given stretch axis
        private float partToMinScale(EManipPart part, ManipBBox bbox)
        {
            LLVector3 bbox_extents = unitVectorToLocalBBoxExtent(partToUnitVector(part), bbox);
            bbox_extents.abs();
            float min_extent = get_default_max_prim_scale();
            for (int i = VX; i <= VZ; i++)
            {
                if (Component(bbox_extents, i) > 0f && Component(bbox_extents, i) < min_extent)
                {
                    min_extent = Component(bbox_extents, i);
                }
            }
            // <AW: opensim-limits>
            //  F32 min_scale_factor = bbox_extents.length() * MIN_PRIM_SCALE / min_extent;
            float min_scale_factor = bbox_extents.length() * getRegionMinPrimScale() / min_extent;
            // </AW: opensim-limits>
            if (getUniform())
            {
                min_scale_factor *= 0.5f;
            }

            return min_scale_factor;
        }

        // virtual: LLManipScale::canAffectSelection() is the library's (cf_manip_scale.cpp canScale, verbatim)
        public override bool canAffectSelection() =>
            mObjectSelection.Count != 0 && ManipState.ExtraBool(mObjectSelection.ScaleExtras, "can_scale");

        // <FS:Zi> Add middle mouse control for switching uniform scaling on the fly
        public override bool handleMiddleMouseDown(int x, int y, int mask)
        {
            LLManipScale.mInvertUniform = true;
            return handleMouseDown(x, y, mask);
        }

        public override bool handleMiddleMouseUp(int x, int y, int mask)
        {
            LLManipScale.mInvertUniform = false;
            return handleMouseUp(x, y, mask);
        }
        // </FS:Zi>

        // ---- helpers ----

        /// <summary>llbox.cpp gBox.render(): the unit cube centred on the origin, as triangles.</summary>
        private void renderUnitBox()
        {
            const float h = 0.5f;
            gGL.begin(ManipGL.Mode.TRIANGLES);
            // +X / -X
            quad(new LLVector3(h, -h, -h), new LLVector3(h, h, -h), new LLVector3(h, h, h), new LLVector3(h, -h, h));
            quad(new LLVector3(-h, -h, -h), new LLVector3(-h, -h, h), new LLVector3(-h, h, h), new LLVector3(-h, h, -h));
            // +Y / -Y
            quad(new LLVector3(-h, h, -h), new LLVector3(-h, h, h), new LLVector3(h, h, h), new LLVector3(h, h, -h));
            quad(new LLVector3(-h, -h, -h), new LLVector3(h, -h, -h), new LLVector3(h, -h, h), new LLVector3(-h, -h, h));
            // +Z / -Z
            quad(new LLVector3(-h, -h, h), new LLVector3(h, -h, h), new LLVector3(h, h, h), new LLVector3(-h, h, h));
            quad(new LLVector3(-h, -h, -h), new LLVector3(-h, h, -h), new LLVector3(h, h, -h), new LLVector3(h, -h, -h));
            gGL.end();
        }

        private void quad(LLVector3 a, LLVector3 b, LLVector3 c, LLVector3 d)
        {
            gGL.vertex3fv(a);
            gGL.vertex3fv(b);
            gGL.vertex3fv(c);
            gGL.vertex3fv(a);
            gGL.vertex3fv(c);
            gGL.vertex3fv(d);
        }

        /// <summary>llrender2dutils.cpp gl_line_3d(start, end, color).</summary>
        private void gl_line_3d(LLVector3 start, LLVector3 end, LLColor4 color)
        {
            gGL.color4fv(color);
            gGL.begin(ManipGL.Mode.LINES);
            {
                gGL.vertex3fv(start);
                gGL.vertex3fv(end);
            }
            gGL.end();
        }

        /// <summary>v3math.h inverse_projected_vec(a, b).</summary>
        private static LLVector3 inverse_projected_vec(LLVector3 a, LLVector3 b)
        {
            LLVector3 normalized_a = a;
            normalized_a.normalize();
            LLVector3 normalized_b = b;
            float b_length = normalized_b.normalize();

            float dot_product = LLVector3.Dot(normalized_a, normalized_b);
            //NB: if a _|_ b, then returns an infinite vector
            return normalized_a * (b_length / dot_product);
        }

        /// <summary>llmath.h is_approx_equal(F32 x, F32 y): the floats' bits differ by less than 2.</summary>
        private static bool is_approx_equal(float x, float y)
        {
            const int COMPARE_MANTISSA_UP_TO_BIT = 0x02;
            return Math.Abs((int)((uint)BitConverter.SingleToInt32Bits(x) - (uint)BitConverter.SingleToInt32Bits(y))) < COMPARE_MANTISSA_UP_TO_BIT;
        }

        /// <summary>llmath.h llceil.</summary>
        private static int llceil(float f) => (int)MathF.Ceiling(f);
    }
}
