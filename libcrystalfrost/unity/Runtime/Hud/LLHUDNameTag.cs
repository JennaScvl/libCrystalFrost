// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llhudnametag.cpp (LLHUDNameTag:

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Manip;

namespace CrystalFrost.Runtime.Hud
{
    public interface INameTagHost
    {
        LLVector3 CameraOrigin { get; }
        LLVector3 CameraAtAxis { get; }
        LLVector3 CameraLeftAxis { get; }
        LLVector3 CameraUpAxis { get; }
        float CameraView { get; }
        float CameraNear { get; }
        int ViewHeightInPixels { get; }
        float PixelAspectRatio { get; }
        float DisplayScaleX { get; }
        float DisplayScaleY { get; }
        int WorldViewLeft { get; }
        int WorldViewBottom { get; }
        int WorldViewRight { get; }
        int WorldViewTop { get; }
        float CameraVelocity { get; }

        bool ProjectPosAgentToScreen(LLVector3 pos_agent, out int x, out int y);

        bool SphereInFrustum(LLVector3 center, float radius);
    }

    public struct LLHUDTextSegmentMetrics
    {
        public float LineHeight;
        public float Width;
    }

    public sealed class LLHUDNameTag
    {
        public const float NAMETAG_MAX_WIDTH = 298f;

        internal const float SPRING_STRENGTH = 0.7f;
        public const float HORIZONTAL_PADDING = 16f;
        public const float VERTICAL_PADDING = 12f;
        public const float LINE_PADDING = 3f;           // aka "leading"
        internal const float BUFFER_SIZE = 2f;
        internal const int NUM_OVERLAP_ITERATIONS = 10;
        internal const float POSITION_DAMPING_TC = 0.2f;
        internal const float MAX_STABLE_CAMERA_VELOCITY = 0.1f;
        internal const float LOD_0_SCREEN_COVERAGE = 0.15f;
        internal const float LOD_1_SCREEN_COVERAGE = 0.30f;
        internal const float LOD_2_SCREEN_COVERAGE = 0.40f;

        internal const int STATUS_BAR_HEIGHT = 26;
        internal const int MENU_BAR_HEIGHT = 18;


        public LLVector3 mPositionGlobal;
        public float mSourceRadius;
        public readonly List<LLHUDTextSegmentMetrics> mTextSegments = new();
        public int mMaxLines = 10;
        public bool mDoFade = true;
        public float mFadeDistance = 8f;
        public float mFadeRange = 4f;
        public bool mVisibleOffScreen;
        public bool mHidden;


        public LLVector3 mPositionAgent;
        public float mLastDistance;
        public bool mVisible;
        public bool mOffscreen;
        public int mLOD;
        public float mWidth;
        public float mHeight;
        public float mMass = 10f;
        public float mRadius = 0.1f;
        public LLVector2 mPositionOffset;
        public LLVector2 mTargetPositionOffset;
        internal LLRectf mSoftScreenRect;


        public LLVector3 RenderPosition;
        public LLVector3 XPixelVec, YPixelVec;
        public float AlphaFactor;
        public int BoxLeft, BoxBottom, BoxRight, BoxTop;
        public int StartSegment;
        public readonly List<float> SegmentBaselines = new();

        public float getDistance() => mLastDistance;

        public void setLOD(int lod)
        {
            mLOD = lod;
        }

        public int getMaxLines()
        {
            switch (mLOD)
            {
                case 0:
                    return mMaxLines;
                case 1:
                    return mMaxLines > 0 ? mMaxLines / 2 : 5;
                case 2:
                    return mMaxLines > 0 ? mMaxLines / 3 : 2;
                default:
                    // label only
                    return 0;
            }
        }

        private int startSegment()
        {
            int max_lines = getMaxLines();
            return max_lines < 0 ? 0 : Math.Max(0, mTextSegments.Count - max_lines);
        }

        public static void getPixelVectors(INameTagHost camera, LLVector3 pos_agent, out LLVector3 up, out LLVector3 right)
        {
            LLVector3 to_vec = pos_agent - camera.CameraOrigin;

            float at_dist = LLVector3.Dot(to_vec, camera.CameraAtAxis);

            float height_meters = at_dist * MathF.Tan(camera.CameraView / 2f);
            float height_pixels = camera.ViewHeightInPixels / 2f;

            float pixel_aspect = camera.PixelAspectRatio;

            float meters_per_pixel = height_meters / height_pixels;
            up = camera.CameraUpAxis * (meters_per_pixel * camera.DisplayScaleY);
            right = camera.CameraLeftAxis * (-1f * pixel_aspect * meters_per_pixel * camera.DisplayScaleX);
        }

        internal void updateVisibility(INameTagHost camera, List<LLHUDNameTag> visible)
        {
            mPositionAgent = mPositionGlobal;

            // push text towards camera by radius of object, but not past camera
            LLVector3 origin = camera.CameraOrigin;
            LLVector3 at = camera.CameraAtAxis;
            LLVector3 vec_from_camera = mPositionAgent - origin;
            LLVector3 dir_from_camera = vec_from_camera;
            dir_from_camera.normVec();

            if (LLVector3.Dot(dir_from_camera, at) <= 0f)
            { //text is behind camera, don't render
                mVisible = false;
                return;
            }

            float near = camera.CameraNear;
            if (LLVector3.Dot(vec_from_camera, at) <= near + 0.1f + mSourceRadius)
            {
                mPositionAgent = origin + vec_from_camera * ((near + 0.1f) / LLVector3.Dot(vec_from_camera, at));
            }
            else
            {
                mPositionAgent -= dir_from_camera * mSourceRadius;
            }

            mLastDistance = (mPositionAgent - origin).magVec();

            if (mLOD >= 3 || mTextSegments.Count == 0 || (mDoFade && (mLastDistance > mFadeDistance + mFadeRange)))
            {
                mVisible = false;
                return;
            }

            getPixelVectors(camera, mPositionAgent, out LLVector3 y_pixel_vec, out LLVector3 x_pixel_vec);

            LLVector3 render_position = mPositionAgent +
                    (x_pixel_vec * mPositionOffset.X) +
                    (y_pixel_vec * mPositionOffset.Y);

            mOffscreen = false;
            if (!camera.SphereInFrustum(render_position, mRadius))
            {
                if (!mVisibleOffScreen)
                {
                    mVisible = false;
                    return;
                }
                else
                {
                    mOffscreen = true;
                }
            }

            mVisible = true;
            visible.Add(this);
        }

        internal LLVector2 updateScreenPos(INameTagHost camera, LLVector2 offset)
        {
            getPixelVectors(camera, mPositionAgent, out LLVector3 y_pixel_vec, out LLVector3 x_pixel_vec);
            LLVector3 world_pos = mPositionAgent + (x_pixel_vec * offset.X) + (y_pixel_vec * offset.Y);
            camera.ProjectPosAgentToScreen(world_pos, out int screen_x, out int screen_y);

            LLVector2 screen_pos_vec = new LLVector2(screen_x, screen_y);

            int left = camera.WorldViewLeft, right = camera.WorldViewRight, top = camera.WorldViewTop;
            int bottom = camera.WorldViewBottom + STATUS_BAR_HEIGHT;

            LLVector2 screen_center;
            screen_center.X = LLMathConst.llclamp(screen_pos_vec.X, left + mWidth * 0.5f, right - mWidth * 0.5f);

            screen_center.Y = LLMathConst.llclamp(screen_pos_vec.Y,
                bottom,
                top - mHeight - MENU_BAR_HEIGHT);
            mSoftScreenRect.setLeftTopAndSize(screen_center.X - (mWidth + BUFFER_SIZE) * 0.5f,
                screen_center.Y + (mHeight + BUFFER_SIZE), mWidth + BUFFER_SIZE, mHeight + BUFFER_SIZE);

            return offset + (screen_center - new LLVector2(screen_x, screen_y));
        }

        internal void updateSize()
        {
            float height = 0f;
            float width = 0f;

            for (int i = startSegment(); i < mTextSegments.Count; ++i)
            {
                LLHUDTextSegmentMetrics segment = mTextSegments[i];
                height += segment.LineHeight;
                height += LINE_PADDING;
                width = LLMathConst.llmax(width, LLMathConst.llmin(segment.Width, NAMETAG_MAX_WIDTH));
            }

            // Don't want line spacing under the last line
            if (height > 0f)
            {
                height -= LINE_PADDING;
            }

            if (width == 0f)
            {
                return;
            }

            width += HORIZONTAL_PADDING;
            height += VERTICAL_PADDING;

            mWidth = width;
            mHeight = height;
        }

        public bool renderText(INameTagHost camera)
        {
            if (!mVisible || mHidden)
            {
                return false;
            }

            float alpha_factor = 1f;
            float text_alpha = 1f;
            if (mDoFade)
            {
                if (mLastDistance > mFadeDistance)
                {
                    alpha_factor = LLMathConst.llmax(0f, 1f - (mLastDistance - mFadeDistance) / mFadeRange);
                    text_alpha *= alpha_factor;
                }
            }
            if (text_alpha < 0.01f)
            {
                return false;
            }
            AlphaFactor = alpha_factor;

            int offset_y = (int)mHeight;

            getPixelVectors(camera, mPositionAgent, out LLVector3 y_pixel_vec, out LLVector3 x_pixel_vec);
            XPixelVec = x_pixel_vec;
            YPixelVec = y_pixel_vec;

            LLVector3 width_vec = x_pixel_vec * mWidth;
            LLVector3 height_vec = y_pixel_vec * mHeight;

            mRadius = (width_vec + height_vec).magVec() * 0.5f;

            LLVector2 screen_offset = updateScreenPos(camera, mPositionOffset);

            RenderPosition = mPositionAgent
                    + (x_pixel_vec * screen_offset.X)
                    + (y_pixel_vec * screen_offset.Y);

            int rect_width = (int)mWidth;
            int rect_height = (int)mHeight;
            int center_y = (int)(-mHeight / 2 + offset_y);
            BoxLeft = 0 - rect_width / 2;
            BoxBottom = center_y - rect_height / 2;
            BoxTop = BoxBottom + rect_height;
            BoxRight = BoxLeft + rect_width;

            float y_offset = offset_y;
            StartSegment = startSegment();
            SegmentBaselines.Clear();
            for (int i = 0; i < mTextSegments.Count; ++i)
            {
                if (i < StartSegment)
                {
                    SegmentBaselines.Add(0f);
                    continue;
                }
                y_offset -= mTextSegments[i].LineHeight;
                y_offset -= LINE_PADDING;
                SegmentBaselines.Add(y_offset);
            }
            return true;
        }
    }

    public sealed class LLHUDNameTagList
    {
        public readonly List<LLHUDNameTag> sHUDObjects = new();
        public readonly List<LLHUDNameTag> sVisibleTextObjects = new();
        private readonly List<LLHUDNameTag> _sorted = new();

        public void add(LLHUDNameTag tag) => sHUDObjects.Add(tag);

        public void remove(LLHUDNameTag tag)
        {
            sHUDObjects.Remove(tag);
            sVisibleTextObjects.Remove(tag);
        }

        public void updateAll(INameTagHost camera, LLSmoothInterpolation interpolation, float screen_area)
        {
            // iterate over all text objects, calculate their restoration forces,
            // and add them to the visible set if they are on screen and close enough
            sVisibleTextObjects.Clear();

            foreach (LLHUDNameTag textp in sHUDObjects)
            {
                textp.mTargetPositionOffset = default;
                textp.updateSize();
                textp.updateVisibility(camera, sVisibleTextObjects);
            }

            // sort back to front for rendering purposes
            StableSortFurtherAway(sVisibleTextObjects);

            // iterate from front to back, and set LOD based on current screen coverage
            float current_screen_area = 0f;
            for (int r = sVisibleTextObjects.Count - 1; r >= 0; --r)
            {
                LLHUDNameTag textp = sVisibleTextObjects[r];
                if (current_screen_area / screen_area > LLHUDNameTag.LOD_2_SCREEN_COVERAGE)
                {
                    textp.setLOD(3);
                }
                else if (current_screen_area / screen_area > LLHUDNameTag.LOD_1_SCREEN_COVERAGE)
                {
                    textp.setLOD(2);
                }
                else if (current_screen_area / screen_area > LLHUDNameTag.LOD_0_SCREEN_COVERAGE)
                {
                    textp.setLOD(1);
                }
                else
                {
                    textp.setLOD(0);
                }
                textp.updateSize();
                // find on-screen position and initialize collision rectangle
                textp.mTargetPositionOffset = textp.updateScreenPos(camera, default);
                current_screen_area += textp.mSoftScreenRect.getWidth() * textp.mSoftScreenRect.getHeight();
            }

            if (camera.CameraVelocity <= LLHUDNameTag.MAX_STABLE_CAMERA_VELOCITY)
            {
                SpreadOverlaps(camera);

                foreach (LLHUDNameTag tag in sVisibleTextObjects)
                {
                    float u = interpolation.getInterpolant(LLHUDNameTag.POSITION_DAMPING_TC);
                    tag.mPositionOffset = new LLVector2(
                        LLMathConst.lerp(tag.mPositionOffset.X, tag.mTargetPositionOffset.X, u),
                        LLMathConst.lerp(tag.mPositionOffset.Y, tag.mTargetPositionOffset.Y, u));
                }
            }

            StableSortFurtherAway(sHUDObjects);
        }

        private void SpreadOverlaps(INameTagHost camera)
        {
            for (int i = 0; i < LLHUDNameTag.NUM_OVERLAP_ITERATIONS; i++)
            {
                for (int s = 0; s < sVisibleTextObjects.Count; ++s)
                {
                    LLHUDNameTag src_textp = sVisibleTextObjects[s];

                    for (int d = s + 1; d < sVisibleTextObjects.Count; ++d)
                    {
                        LLHUDNameTag dst_textp = sVisibleTextObjects[d];

                        if (src_textp.mSoftScreenRect.overlaps(dst_textp.mSoftScreenRect))
                        {
                            LLRectf intersect_rect = src_textp.mSoftScreenRect;
                            intersect_rect.intersectWith(dst_textp.mSoftScreenRect);
                            intersect_rect.stretch(-LLHUDNameTag.BUFFER_SIZE * 0.5f);

                            float src_center_x = src_textp.mSoftScreenRect.getCenterX();
                            float src_center_y = src_textp.mSoftScreenRect.getCenterY();
                            float dst_center_x = dst_textp.mSoftScreenRect.getCenterX();
                            float dst_center_y = dst_textp.mSoftScreenRect.getCenterY();
                            LLVector2 force = new LLVector2(dst_center_x - src_center_x, dst_center_y - src_center_y);
                            force.normVec();

                            LLVector2 src_force = force * -1f;
                            LLVector2 dst_force = force;

                            float src_mult = dst_textp.mMass / (dst_textp.mMass + src_textp.mMass);
                            float dst_mult = 1f - src_mult;
                            float src_aspect_ratio = src_textp.mSoftScreenRect.getWidth() / src_textp.mSoftScreenRect.getHeight();
                            float dst_aspect_ratio = dst_textp.mSoftScreenRect.getWidth() / dst_textp.mSoftScreenRect.getHeight();
                            src_force.Y *= src_aspect_ratio;
                            src_force.normVec();
                            dst_force.Y *= dst_aspect_ratio;
                            dst_force.normVec();

                            float w = intersect_rect.getWidth(), h = intersect_rect.getHeight();
                            src_force.X *= LLMathConst.llmin(w * src_mult, h * LLHUDNameTag.SPRING_STRENGTH);
                            src_force.Y *= LLMathConst.llmin(h * src_mult, w * LLHUDNameTag.SPRING_STRENGTH);
                            dst_force.X *= LLMathConst.llmin(w * dst_mult, h * LLHUDNameTag.SPRING_STRENGTH);
                            dst_force.Y *= LLMathConst.llmin(h * dst_mult, w * LLHUDNameTag.SPRING_STRENGTH);

                            src_textp.mTargetPositionOffset += src_force;
                            dst_textp.mTargetPositionOffset += dst_force;
                            src_textp.mTargetPositionOffset = src_textp.updateScreenPos(camera, src_textp.mTargetPositionOffset);
                            dst_textp.mTargetPositionOffset = dst_textp.updateScreenPos(camera, dst_textp.mTargetPositionOffset);
                        }
                    }
                }
            }
        }

        private void StableSortFurtherAway(List<LLHUDNameTag> list)
        {
            for (int i = 1; i < list.Count; ++i)
            {
                LLHUDNameTag item = list[i];
                int j = i - 1;
                while (j >= 0 && list[j].getDistance() < item.getDistance())
                {
                    list[j + 1] = list[j];
                    --j;
                }
                list[j + 1] = item;
            }
        }
    }

    public static class LLVOAvatarNameTag
    {
        public const float CHAT_NORMAL_RADIUS = 20f;
        public const float NAMETAG_VERTICAL_SCREEN_OFFSET = 25f;
        public const int MAX_LINES = 11;

        public static LLHUDNameTag create()
        {
            var tag = new LLHUDNameTag
            {
                mVisibleOffScreen = true,
                mMaxLines = MAX_LINES,
                mFadeDistance = CHAT_NORMAL_RADIUS,
                mFadeRange = 5f,
            };
            // ...not using chat bubbles, just names
            tag.mFadeDistance = CHAT_NORMAL_RADIUS;
            tag.mFadeRange = 5f;
            tag.mVisibleOffScreen = false;
            return tag;
        }

        public static LLVector3 offsetNamePosition(INameTagHost camera, LLVector3 name_position, LLVector3 root_pos_last,
                                                   LLVector3 world_up, float z_offset)
        {
            LLHUDNameTag.getPixelVectors(camera, root_pos_last, out LLVector3 pixel_up_vec, out _);
            name_position += pixel_up_vec * NAMETAG_VERTICAL_SCREEN_OFFSET;
            name_position += world_up * z_offset;
            return name_position;
        }
    }

    internal struct LLRectf
    {
        public float mLeft, mTop, mRight, mBottom;

        public float getWidth() => mRight - mLeft;
        public float getHeight() => mTop - mBottom;
        public float getCenterX() => (mLeft + mRight) / 2;
        public float getCenterY() => (mTop + mBottom) / 2;

        public void setLeftTopAndSize(float left, float top, float width, float height)
        {
            mLeft = left;
            mTop = top;
            mRight = left + width;
            mBottom = top - height;
        }

        public bool overlaps(LLRectf rect) =>
            !(mLeft > rect.mRight
              || mRight < rect.mLeft
              || mBottom > rect.mTop
              || mTop < rect.mBottom);

        public void intersectWith(LLRectf other)
        {
            mLeft = LLMathConst.llmax(mLeft, other.mLeft);
            mRight = LLMathConst.llmin(mRight, other.mRight);
            mBottom = LLMathConst.llmax(mBottom, other.mBottom);
            mTop = LLMathConst.llmin(mTop, other.mTop);
            if (mLeft > mRight)
            {
                mLeft = mRight;
            }
            if (mBottom > mTop)
            {
                mBottom = mTop;
            }
        }

        public void stretch(float delta)
        {
            mLeft -= delta;
            mRight += delta;
            mTop += delta;
            mBottom -= delta;
            mLeft = LLMathConst.llmin(mLeft, mRight);
            mBottom = LLMathConst.llmin(mBottom, mTop);
        }
    }
}
