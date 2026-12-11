// libcrystalfrost - the build tools' manipulators, ported from newview/llmanip.cpp (see port/cf_manip_model.h).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
//
// Firestorm's LLManip with the camera, the pointer and the drawing the renderer's (IManipHost, ManipGL) and the
// selection the library's (ManipState). Where Firestorm works in global coordinates (LLVector3d) this works in the
// agent frame, in doubles where Firestorm does: the difference is a constant offset over a drag.
using System;

namespace CrystalFrost.Runtime.Manip
{
    public abstract class LLManip
    {
        // llmanip.h
        public const int MIN_DIVISION_PIXEL_WIDTH = 3;
        // llmanip.cpp
        protected const int VERTICAL_OFFSET = 50;

        public const int MASK_NONE = 0;
        public const int MASK_CONTROL = 1;
        public const int MASK_ALT = 2;
        public const int MASK_SHIFT = 4;
        public const int MASK_COPY = MASK_SHIFT;   // llmaniptranslate.cpp / lltool.h

        // llmanip.cpp statics (shared by every manipulator, as in Firestorm)
        protected static float sHelpTextVisibleTime = 2f;
        protected static float sHelpTextFadeTime = 2f;
        protected static int sNumTimesHelpTextShown = 0;
        protected static int sMaxTimesShowHelpText = 5;
        protected static float sGridMaxSubdivisionLevel = 32f;
        protected static float sGridMinSubdivisionLevel = 1f / 32f;
        protected static LLVector2 sTickLabelSpacing = new LLVector2(60f, 25f);

        protected const int VX = 0;
        protected const int VY = 1;
        protected const int VZ = 2;
        protected const int VALPHA = 3;

        protected readonly IManipHost mHost;
        protected ManipState mObjectSelection = new ManipState();
        protected ManipGL gGL;

        /// <summary>LLFrameTimer mHelpTextTimer: when it was last reset (IManipHost.Now).</summary>
        protected double mHelpTextTimerStart;
        protected bool mInSnapRegime;
        protected EManipPart mHighlightedPart = EManipPart.LL_NO_PART;
        protected EManipPart mManipPart = EManipPart.LL_NO_PART;
        /// <summary>LLTool::hasMouseCapture(): a drag started on a handle and hasn't ended.</summary>
        protected bool mHasMouseCapture;

        /// <summary>LLSmoothInterpolation, stepped by the renderer once per frame.</summary>
        public static readonly LLSmoothInterpolation Smooth = new LLSmoothInterpolation();

        protected LLManip(IManipHost host)
        {
            mHost = host;
        }

        /// <summary>The tool name the library knows this manipulator by ("translate", "rotate", "scale").</summary>
        public abstract string ToolName { get; }

        public EManipPart getHighlightedPart() => mHighlightedPart;
        public EManipPart getManipPart() => mManipPart;
        public bool hasMouseCapture() => mHasMouseCapture;

        /// <summary>The library's latest "state" for the selection (LLManip::handleSelect: mObjectSelection).</summary>
        public virtual void setSelection(ManipState state) => mObjectSelection = state;

        public abstract bool handleMouseDown(int x, int y, int mask);
        /// <summary>The pointer moved (or a frame passed while dragging): highlight, or drag.</summary>
        public abstract bool handleHover(int x, int y, int mask);
        public abstract bool handleMouseUp(int x, int y, int mask);
        public abstract bool handleMouseDownOnPart(int x, int y, int mask);
        public abstract void highlightManipulators(int x, int y);
        public abstract bool canAffectSelection();
        public abstract void render(ManipGL gl);

        /// <summary>Middle button (LLToolCompScale: uniform scaling on the fly); nothing by default.</summary>
        public virtual bool handleMiddleMouseDown(int x, int y, int mask) => false;
        public virtual bool handleMiddleMouseUp(int x, int y, int mask) => false;

        /// <summary>The library's tool lost the selection or the tool changed: LLManip::handleDeselect.</summary>
        public virtual void handleDeselect()
        {
            if (mHasMouseCapture)
            {
                mHasMouseCapture = false;
                mHost.Send(ToolName, "end");
            }
            mHighlightedPart = EManipPart.LL_NO_PART;
            mManipPart = EManipPart.LL_NO_PART;
        }

        protected void setMouseCapture(bool capture) => mHasMouseCapture = capture;

        protected float helpTextElapsed() => (float)(mHost.Now - mHelpTextTimerStart);

        // ---- llmanip.cpp ------------------------------------------------------------------------------------

        protected void getManipNormal(EManipPart manip, out LLVector3 normal)
        {
            LLQuaternion grid_rotation = mObjectSelection.GridRotation;

            if (manip >= EManipPart.LL_X_ARROW && manip <= EManipPart.LL_Z_ARROW)
            {
                getManipAxis(manip, out LLVector3 arrow_axis);

                LLVector3 cross = LLVector3.Cross(arrow_axis, mHost.CameraAtAxis);
                normal = LLVector3.Cross(cross, arrow_axis);
                normal.normVec();
            }
            else if (manip >= EManipPart.LL_YZ_PLANE && manip <= EManipPart.LL_XY_PLANE)
            {
                switch (manip)
                {
                    case EManipPart.LL_YZ_PLANE:
                        normal = LLVector3.x_axis;
                        break;
                    case EManipPart.LL_XZ_PLANE:
                        normal = LLVector3.y_axis;
                        break;
                    case EManipPart.LL_XY_PLANE:
                        normal = LLVector3.z_axis;
                        break;
                    default:
                        normal = LLVector3.zero;
                        break;
                }
                normal.rotVec(grid_rotation);
            }
            else
            {
                normal = LLVector3.zero;
            }
        }

        protected bool getManipAxis(EManipPart manip, out LLVector3 axis)
        {
            LLQuaternion grid_rotation = mObjectSelection.GridRotation;

            if (manip == EManipPart.LL_X_ARROW)
            {
                axis = LLVector3.x_axis;
            }
            else if (manip == EManipPart.LL_Y_ARROW)
            {
                axis = LLVector3.y_axis;
            }
            else if (manip == EManipPart.LL_Z_ARROW)
            {
                axis = LLVector3.z_axis;
            }
            else
            {
                axis = LLVector3.zero;
                return false;
            }

            axis.rotVec(grid_rotation);
            return true;
        }

        protected float getSubdivisionLevel(LLVector3 reference_point, LLVector3 translate_axis, float grid_scale,
            int min_pixel_spacing = MIN_DIVISION_PIXEL_WIDTH, float min_subdivisions = float.NaN, float max_subdivisions = float.NaN)
        {
            if (float.IsNaN(min_subdivisions)) min_subdivisions = sGridMinSubdivisionLevel;
            if (float.IsNaN(max_subdivisions)) max_subdivisions = sGridMaxSubdivisionLevel;

            //update current snap subdivision level
            LLVector3 cam_to_reference;
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                cam_to_reference = new LLVector3(1f / mObjectSelection.HudZoom, 0f, 0f);
            }
            else
            {
                cam_to_reference = reference_point - mHost.CameraOrigin;
            }
            float current_range = cam_to_reference.normVec();

            float projected_translation_axis_length = LLVector3.Cross(translate_axis, cam_to_reference).magVec();
            float subdivisions = LLMathConst.llmax(projected_translation_axis_length * grid_scale / (current_range / mHost.PixelMeterRatio * min_pixel_spacing), 0f);
            // figure out nearest power of 2 that subdivides grid_scale with result > min_pixel_spacing
            subdivisions = LLMathConst.llclamp(MathF.Pow(2f, LLMathConst.llfloor(MathF.Log(subdivisions) / MathF.Log(2f))), min_subdivisions, max_subdivisions);

            return subdivisions;
        }

        protected void updateGridSettings()
        {
            sGridMaxSubdivisionLevel = mObjectSelection.GetBOOL("GridSubUnit") ? (float)mObjectSelection.GetS32("GridSubdivision", 32) : 1f;
        }

        protected bool getMousePointOnPlaneAgent(out LLVector3 point, int x, int y, LLVector3 origin, LLVector3 normal)
        {
            bool result = getMousePointOnPlaneGlobal(out LLVector3d global_point, x, y, new LLVector3d(origin), normal);
            point = new LLVector3(global_point);
            return result;
        }

        protected bool getMousePointOnPlaneGlobal(out LLVector3d point, int x, int y, LLVector3d origin, LLVector3 normal)
        {
            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                bool result = false;
                float mouse_x = ((float)x / mHost.WorldViewWidthScaled - 0.5f) * mHost.CameraAspect / mObjectSelection.HudZoom;
                float mouse_y = ((float)y / mHost.WorldViewHeightScaled - 0.5f) / mObjectSelection.HudZoom;

                LLVector3 origin_agent = new LLVector3(origin);
                LLVector3 mouse_pos = new LLVector3(0f, -mouse_x, mouse_y);
                if (LLMathConst.llabs(normal.X) < 0.001f)
                {
                    // use largish value that should be outside HUD manipulation range
                    mouse_pos.X = 10f;
                }
                else
                {
                    mouse_pos.X = LLVector3.Dot(normal, origin_agent - mouse_pos) / normal.X;
                    result = true;
                }

                point = new LLVector3d(mouse_pos);
                return result;
            }
            else
            {
                return mousePointOnPlaneGlobal(out point, x, y, origin, normal);
            }
        }

        /// <summary>LLViewerWindow::mousePointOnPlaneGlobal (port/seams/llviewerwindow.cpp).</summary>
        protected bool mousePointOnPlaneGlobal(out LLVector3d point, int x, int y, LLVector3d plane_point_global, LLVector3 plane_normal_global)
        {
            LLVector3d mouse_direction_global_d = new LLVector3d(mHost.MouseDirectionGlobal(x, y));
            LLVector3d plane_normal_global_d = new LLVector3d(plane_normal_global);
            double plane_mouse_dot = Dot(plane_normal_global_d, mouse_direction_global_d);
            LLVector3d camera = new LLVector3d(mHost.CameraOrigin);
            LLVector3d plane_origin_camera_rel = plane_point_global - camera;
            double mouse_look_at_scale = Dot(plane_normal_global_d, plane_origin_camera_rel) / plane_mouse_dot;
            if (Math.Abs(plane_mouse_dot) < 0.00001)
            {
                // if mouse is parallel to plane, return closest point on line through plane origin
                // that is parallel to camera plane by scaling mouse direction vector
                // by distance to plane origin, modulated by deviation of mouse direction from plane origin
                LLVector3d plane_origin_dir = plane_origin_camera_rel;
                plane_origin_dir.normalize();

                mouse_look_at_scale = plane_origin_camera_rel.magVec() / Dot(plane_origin_dir, mouse_direction_global_d);
            }

            point = camera + mouse_look_at_scale * mouse_direction_global_d;

            return mouse_look_at_scale > 0.0;
        }

        // Given the line defined by mouse cursor (a1 + a_param*(a2-a1)) and the line defined by b1 + b_param*(b2-b1),
        // returns a_param and b_param for the points where lines are closest to each other.
        // Returns false if the two lines are parallel.
        protected bool nearestPointOnLineFromMouse(int x, int y, LLVector3 b1, LLVector3 b2, ref float a_param, ref float b_param)
        {
            LLVector3 a1;
            LLVector3 a2;

            if (mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD)
            {
                float mouse_x = (((float)x / mHost.WorldViewWidthScaled) - 0.5f) * mHost.CameraAspect / mObjectSelection.HudZoom;
                float mouse_y = (((float)y / mHost.WorldViewHeightScaled) - 0.5f) / mObjectSelection.HudZoom;
                a1 = new LLVector3(LLMathConst.llmin(b1.X - 0.1f, b2.X - 0.1f, 0f), -mouse_x, mouse_y);
                a2 = a1 + new LLVector3(1f, 0f, 0f);
            }
            else
            {
                a1 = mHost.CameraOrigin;
                a2 = mHost.CameraOrigin + mHost.MouseDirectionGlobal(x, y);
            }

            bool parallel = true;
            LLVector3 a = a2 - a1;
            LLVector3 b = b2 - b1;

            LLVector3 normal;
            float dist, denom;
            normal = LLVector3.Cross(LLVector3.Cross(b, a), b);   // normal to plane (P) through b and (shortest line between a and b)
            normal.normVec();
            dist = LLVector3.Dot(b1, normal);           // distance from origin to P

            denom = LLVector3.Dot(normal, a);
            if ((denom < -LLMathConst.F_APPROXIMATELY_ZERO) || (LLMathConst.F_APPROXIMATELY_ZERO < denom))
            {
                a_param = (dist - LLVector3.Dot(normal, a1)) / denom;
                parallel = false;
            }

            normal = LLVector3.Cross(LLVector3.Cross(a, b), a);   // normal to plane (P) through a and (shortest line between a and b)
            normal.normVec();
            dist = LLVector3.Dot(a1, normal);           // distance from origin to P
            denom = LLVector3.Dot(normal, b);
            if ((denom < -LLMathConst.F_APPROXIMATELY_ZERO) || (LLMathConst.F_APPROXIMATELY_ZERO < denom))
            {
                b_param = (dist - LLVector3.Dot(normal, b1)) / denom;
                parallel = false;
            }

            return parallel;
        }

        protected LLVector3 getSavedPivotPoint() => mObjectSelection.SavedPivot;

        /// <summary>LLManip::getPivotPoint() (<FS:KC> pivot point controls): the library computes it.</summary>
        protected LLVector3 getPivotPoint() => mObjectSelection.Pivot;

        public void renderGuidelines(ManipGL gl, bool draw_x = true, bool draw_y = true, bool draw_z = true)
        {
            gGL = gl;
            LLVector3 grid_origin = mObjectSelection.GridOrigin;
            LLQuaternion grid_rot = mObjectSelection.GridRotation;

            if (!mObjectSelection.HasRoot)
            {
                return;
            }

            LLVector3 center_agent = getPivotPoint();

            gGL.pushMatrix();
            {
                gGL.translatef(center_agent.X, center_agent.Y, center_agent.Z);

                gGL.rotate(grid_rot);

                // <FS> OpenSim support
                float region_size = mObjectSelection.RegionWidth;
                // </FS> OpenSim support

                const float LINE_ALPHA = 0.33f;

                gGL.LineWidth = 1.5f;

                // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
                LLColor4 color;
                if (draw_x)
                {
                    color = getUserEditColor(VX, LINE_ALPHA);
                    gGL.color4f(color.R, color.G, color.B, color.A);
                    gGL.begin(ManipGL.Mode.LINES);
                    gGL.vertex3f(-region_size, 0f, 0f);
                    gGL.vertex3f(region_size, 0f, 0f);
                    gGL.end();
                }

                if (draw_y)
                {
                    color = getUserEditColor(VY, LINE_ALPHA);
                    gGL.color4f(color.R, color.G, color.B, color.A);
                    gGL.begin(ManipGL.Mode.LINES);
                    gGL.vertex3f(0f, -region_size, 0f);
                    gGL.vertex3f(0f, region_size, 0f);
                    gGL.end();
                }

                if (draw_z)
                {
                    color = getUserEditColor(VZ, LINE_ALPHA);
                    gGL.color4f(color.R, color.G, color.B, color.A);
                    gGL.begin(ManipGL.Mode.LINES);
                    gGL.vertex3f(0f, 0f, -region_size);
                    gGL.vertex3f(0f, 0f, region_size);
                    gGL.end();
                }
                gGL.LineWidth = 1f;
            }
            gGL.popMatrix();
        }

        /// <summary>LLManip::renderXYZ: the position / rotation / scale readout above the world view's centre.</summary>
        protected void renderXYZ(LLVector3 vec)
        {
            const int PAD = 10;
            int window_center_x = mHost.WorldViewWidthScaled / 2;
            int window_center_y = mHost.WorldViewHeightScaled / 2;
            int vertical_offset = window_center_y - VERTICAL_OFFSET;

            // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
            LLColor4 backgroudColor = getUserEditColor(VALPHA, 0.7f);
            // (the display scale is applied by the renderer: these are scaled coordinates)
            gGL.screenRect(window_center_x - 115, window_center_y + vertical_offset - PAD, 235, PAD * 2 + 10, backgroudColor);

            string feedback_stringX = "X: " + format3(vec.X);
            string feedback_stringY = "Y: " + format3(vec.Y);
            string feedback_stringZ = "Z: " + format3(vec.Z);

            // <FS:AR> [FIRE-36909] Build Tools - text shadowing
            if (getUserEditHintTextShadow())
            {
                // render drop shadowed text (manually because of bigger 'distance')
                gGL.screenText(feedback_stringX, window_center_x - 102f + 1f, (window_center_y + vertical_offset) - 2f, ManipFont.SansSerif, LLColor4.black);
                gGL.screenText(feedback_stringY, window_center_x - 27f + 1f, (window_center_y + vertical_offset) - 2f, ManipFont.SansSerif, LLColor4.black);
                gGL.screenText(feedback_stringZ, window_center_x + 48f + 1f, (window_center_y + vertical_offset) - 2f, ManipFont.SansSerif, LLColor4.black);
            }

            gGL.screenText(feedback_stringX, window_center_x - 102f, window_center_y + vertical_offset, ManipFont.SansSerif, getUserEditColor(VX));
            gGL.screenText(feedback_stringY, window_center_x - 27f, window_center_y + vertical_offset, ManipFont.SansSerif, getUserEditColor(VY));
            gGL.screenText(feedback_stringZ, window_center_x + 48f, window_center_y + vertical_offset, ManipFont.SansSerif, getUserEditColor(VZ));
        }

        /// <summary>llformat("%.3f") in the user's locale (LLLocale::USER_LOCALE: the decimal point the library uses).</summary>
        protected string format3(float v) =>
            v.ToString("F3", System.Globalization.CultureInfo.InvariantCulture).Replace(".", mObjectSelection.DecimalPoint);

        protected void renderTickText(LLVector3 pos, string text, LLColor4 color)
        {
            bool hud_selection = mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD;
            gGL.matrixModeModelview();
            gGL.pushMatrix();
            LLVector3 render_pos = pos;
            if (hud_selection)
            {
                float zoom_amt = mObjectSelection.HudZoom;
                float inv_zoom_amt = 1f / zoom_amt;
                // scale text back up to counter-act zoom level
                render_pos = pos * zoom_amt;
                gGL.scalef(inv_zoom_amt, inv_zoom_amt, inv_zoom_amt);
            }

            // render shadow first
            LLColor4 shadow_color = LLColor4.black;
            shadow_color.A = color.A * 0.5f;
            gGL.ShadowViewport = true;
            gGL.hudText(text, render_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, shadow_color, false);
            gGL.ShadowViewport = false;
            gGL.hudText(text, render_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, color, false);

            gGL.popMatrix();
        }

        protected void renderTickValue(LLVector3 pos, float value, string suffix, LLColor4 color)
        {
            string val_string;
            string fraction_string;
            float val_to_print = ll_round(value, 0.001f);
            int fractional_portion = LLMathConst.ll_round((LLMathConst.llabs(val_to_print) % 1f) * 100f);
            if (val_to_print < 0f)
            {
                if (fractional_portion == 0)
                {
                    val_string = $"-{lltrunc(LLMathConst.llabs(val_to_print))}{suffix}";
                }
                else
                {
                    val_string = $"-{lltrunc(LLMathConst.llabs(val_to_print))}";
                }
            }
            else
            {
                if (fractional_portion == 0)
                {
                    val_string = $"{lltrunc(LLMathConst.llabs(val_to_print))}{suffix}";
                }
                else
                {
                    val_string = $"{lltrunc(val_to_print)}";
                }
            }

            bool hud_selection = mObjectSelection.SelectType == ESelectType.SELECT_TYPE_HUD;
            gGL.matrixModeModelview();
            gGL.pushMatrix();
            {
                LLVector3 render_pos = pos;
                if (hud_selection)
                {
                    float zoom_amt = mObjectSelection.HudZoom;
                    float inv_zoom_amt = 1f / zoom_amt;
                    // scale text back up to counter-act zoom level
                    render_pos = pos * zoom_amt;
                    gGL.scalef(inv_zoom_amt, inv_zoom_amt, inv_zoom_amt);
                }

                if (fractional_portion != 0)
                {
                    fraction_string = $"{mObjectSelection.DecimalPoint}{fractional_portion:00}{suffix}";

                    gGL.hudText(val_string, render_pos, ManipFont.SansSerif, ManipTextAnchor.Right, 0f, 3f, color, true);
                    gGL.hudText(fraction_string, render_pos, ManipFont.SansSerifSmall, ManipTextAnchor.Left, 1f, 3f, color, true);
                }
                else
                {
                    gGL.hudText(val_string, render_pos, ManipFont.SansSerif, ManipTextAnchor.Center, 0f, 3f, color, true);
                }
            }
            gGL.popMatrix();
        }

        protected LLColor4 setupSnapGuideRenderPass(int pass)
        {
            LLColor4 grid_color_fg = mObjectSelection.GetColor("GridlineColor");
            LLColor4 grid_color_bg = mObjectSelection.GetColor("GridlineBGColor");
            LLColor4 grid_color_shadow = mObjectSelection.GetColor("GridlineShadowColor");

            LLColor4 line_color = default;
            float line_alpha = mObjectSelection.GetF32("GridOpacity", 0.7f);

            switch (pass)
            {
                case 0:
                    // shadow
                    gGL.ShadowViewport = true;
                    line_color = grid_color_shadow;
                    line_color.A *= line_alpha;
                    gGL.LineWidth = 2f;
                    break;
                case 1:
                    // hidden lines
                    gGL.ShadowViewport = false;
                    line_color = grid_color_bg;
                    line_color.A *= line_alpha;
                    gGL.LineWidth = 1f;
                    break;
                case 2:
                    // visible lines
                    line_color = grid_color_fg;
                    line_color.A *= line_alpha;
                    break;
            }

            return line_color;
        }

        // <FS:AR> [FIRE-36909] Build Tools - Provide Accessibility(Color Config)
        protected LLColor4 getUserEditColor(int axis, float alpha = 1f)
        {
            LLColor4 color = default;
            switch (axis)
            {
                case VX:
                    color = mObjectSelection.GetColor("BuildToolsXAxisColor");
                    break;
                case VY:
                    color = mObjectSelection.GetColor("BuildToolsYAxisColor");
                    break;
                case VZ:
                    color = mObjectSelection.GetColor("BuildToolsZAxisColor");
                    break;
                case VALPHA:
                    color = mObjectSelection.GetColor("BuildToolsTextBackgroundColor");
                    break;
                default:
                    break;
            }

            color.A *= alpha;

            return color;
        }

        protected float getUserEditHandleScaling() => mObjectSelection.GetF32("FSBuildPrefs_EditHandleScaling", 1f);

        protected bool getUserEditHintTextShadow() => mObjectSelection.GetBOOL("FSBuildPrefs_EditTextShadowing", true);
        // </FS:AR> [FIRE-36909]

        // ---- llmath helpers the manipulators use ----

        /// <summary>llmath.h ll_round(F32 val, F32 nearest).</summary>
        protected static float ll_round(float val, float nearest) => MathF.Floor(val * (1f / nearest) + 0.5f) * nearest;

        /// <summary>llmath.h lltrunc.</summary>
        protected static int lltrunc(float f) => (int)f;

        /// <summary>LLVector3d operator*(a, b): the dot product.</summary>
        protected static double Dot(LLVector3d a, LLVector3d b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;

        protected static float Component(LLVector3 v, int i) => i == 0 ? v.X : (i == 1 ? v.Y : v.Z);

        protected static void SetComponent(ref LLVector3 v, int i, float value)
        {
            if (i == 0) v.X = value;
            else if (i == 1) v.Y = value;
            else v.Z = value;
        }
    }
}
