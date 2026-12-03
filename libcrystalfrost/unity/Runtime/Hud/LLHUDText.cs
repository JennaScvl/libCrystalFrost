// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llhudtext.cpp (LLHUDText: addLine's

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Hud
{
    public sealed class LLHUDText
    {
        public const float HORIZONTAL_PADDING = 15f;
        public const float VERTICAL_PADDING = 12f;
        public const float BUFFER_SIZE = 2f;
        public const float HUD_TEXT_MAX_WIDTH = 190f;
        public const float HUD_TEXT_MAX_WIDTH_NO_BUBBLE = 1000f;
        public const float MAX_DRAW_DISTANCE = 300f;

        public struct Segment
        {
            public string Text;
            public float LineHeight;
            public float Width;
            public bool IsBlank;
        }


        public LLVector3 mPositionGlobal;
        public float mSourceRadius;
        public float mColorR = 1f, mColorG = 1f, mColorB = 1f, mColorA = 1f;
        public readonly List<Segment> mTextSegments = new();
        public int mMaxLines = -1;
        public bool mDoFade = true;
        public float mFadeDistance = 8f;
        public float mFadeRange = 4f;
        public float mMaxDrawDistance = MAX_DRAW_DISTANCE;
        public bool mOnHUDAttachment;
        public bool mHidden;


        public LLVector3 mPositionAgent;
        public float mLastDistance;
        public bool mVisible;
        public float mWidth;
        public float mHeight;
        public float mRadius = 0.1f;


        public LLVector3 RenderPosition;
        public LLVector3 XPixelVec, YPixelVec;
        public float AlphaFactor;
        public int StartSegment;
        public readonly List<float> SegmentBaselines = new();
        public float TextAlpha;

        public void setString(string text_utf8, Func<string, float> width, float lineHeight)
        {
            mTextSegments.Clear();
            if (string.IsNullOrEmpty(text_utf8))
            {
                return;
            }
            foreach (string token in text_utf8.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                int line_length = 0;
                do
                {
                    string rest = token.Substring(line_length);
                    int segment_length = maxDrawableChars(rest, HUD_TEXT_MAX_WIDTH_NO_BUBBLE, width);
                    if (segment_length <= 0)
                    {
                        segment_length = 1;
                    }
                    string segment = rest.Substring(0, segment_length);
                    mTextSegments.Add(new Segment
                    {
                        Text = segment,
                        LineHeight = lineHeight,
                        Width = width(segment),
                        IsBlank = segment.Trim().Length == 0,
                    });
                    line_length += segment_length;
                }
                while (line_length != token.Length);
            }
        }

        internal static int maxDrawableChars(string wchars, float max_pixels, Func<string, float> width)
        {
            if (string.IsNullOrEmpty(wchars))
            {
                return 0;
            }
            bool clip = false;
            int start_of_last_word = 0;
            bool in_word = false;
            int i;
            for (i = 0; i < wchars.Length; i++)
            {
                char wch = wchars[i];
                if (in_word)
                {
                    if (char.IsWhiteSpace(wch))
                    {
                        if (wch != ' ')
                        {
                            in_word = false;
                        }
                    }
                    if (iswindividual(wch))
                    {
                        if (i + 1 < wchars.Length && char.IsPunctuation(wchars[i + 1]))
                        {
                            in_word = true;
                        }
                        else
                        {
                            in_word = false;
                            start_of_last_word = i;
                        }
                    }
                }
                else
                {
                    start_of_last_word = i;
                    if (!char.IsWhiteSpace(wch) || !iswindividual(wch))
                    {
                        in_word = true;
                    }
                }

                float cur_x = MathF.Round(width(wchars.Substring(0, i + 1)));
                if (max_pixels < cur_x)
                {
                    clip = true;
                    break;
                }
            }
            if (clip && start_of_last_word != 0)
            {
                i = start_of_last_word;
            }
            return i;
        }

        private static bool iswindividual(char c) =>
            (c >= '　' && c <= '鿿') || (c >= '가' && c <= '힯') || (c >= '豈' && c <= '﫿')
            || (c >= '＀' && c <= '￯');

        public int getMaxLines() => mMaxLines;

        private int startSegment()
        {
            int max_lines = getMaxLines();
            return max_lines < 0 ? 0 : Math.Max(0, mTextSegments.Count - max_lines);
        }

        internal void updateSize()
        {
            float height = 0f;
            float width = 0f;
            for (int i = startSegment(); i < mTextSegments.Count; ++i)
            {
                Segment s = mTextSegments[i];
                height += s.LineHeight - 1f; // correction factor to match legacy font metrics
                width = MathF.Max(width, MathF.Min(s.Width, HUD_TEXT_MAX_WIDTH));
            }
            if (width == 0f)
            {
                return;
            }
            width += HORIZONTAL_PADDING;
            height += VERTICAL_PADDING;

            const float u = 1f;
            mWidth = MathF.Max(width, LLMathConst.lerp(mWidth, width, u));
            mHeight = MathF.Max(height, LLMathConst.lerp(mHeight, height, u));
        }

        public static void HudPixelVectors(LLVector3 hudRight, LLVector3 hudUp, int worldViewHeightScaled,
                                           out LLVector3 x_pixel_vec, out LLVector3 y_pixel_vec)
        {
            float h = Math.Max(1, worldViewHeightScaled);
            x_pixel_vec = hudRight / h;
            y_pixel_vec = hudUp / h;
        }

        internal void updateVisibility(INameTagHost camera, LLHUDTextList list)
        {
            mPositionAgent = mPositionGlobal;

            // for now, all text on hud objects is visible
            if (mOnHUDAttachment)
            {
                mVisible = true;
                list.sVisibleHUDTextObjects.Add(this);
                mLastDistance = mPositionAgent.X;
                return;
            }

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

            if (mTextSegments.Count == 0 || (mDoFade && (mLastDistance > mFadeDistance + mFadeRange)))
            {
                mVisible = false;
                return;
            }

            LLVector3 pos_agent_center = mPositionGlobal - dir_from_camera;
            float last_distance_center = (pos_agent_center - origin).magVec();
            float max_draw_distance = LLMathConst.llclamp(mMaxDrawDistance, 0f, MAX_DRAW_DISTANCE);
            if (last_distance_center > max_draw_distance)
            {
                mVisible = false;
                return;
            }

            LLVector3 render_position = mPositionAgent;

            if (!camera.SphereInFrustum(render_position, mRadius))
            {
                mVisible = false;
                return;
            }

            mVisible = true;
            list.sVisibleTextObjects.Add(this);
        }

        public bool renderText(INameTagHost camera, LLVector3 hudXPixelVec = default, LLVector3 hudYPixelVec = default)
        {
            if (!mVisible || mHidden)
            {
                return false;
            }

            float alpha_factor = 1f;
            float text_alpha = mColorA;
            if (mDoFade)
            {
                if (mLastDistance > mFadeDistance && mFadeRange > 0f)
                {
                    alpha_factor = MathF.Max(0f, 1f - (mLastDistance - mFadeDistance) / mFadeRange);
                    text_alpha *= alpha_factor;
                }
            }
            if (text_alpha < 0.01f)
            {
                return false;
            }
            if (mTextSegments.Count == 1 && mTextSegments[0].IsBlank)
            {
                return false;
            }
            AlphaFactor = alpha_factor;
            TextAlpha = mColorA * alpha_factor;

            int offset_y = (int)mHeight;

            LLVector3 x_pixel_vec, y_pixel_vec;
            if (mOnHUDAttachment)
            {
                x_pixel_vec = hudXPixelVec;
                y_pixel_vec = hudYPixelVec;
            }
            else
            {
                LLHUDNameTag.getPixelVectors(camera, mPositionAgent, out y_pixel_vec, out x_pixel_vec);
            }
            XPixelVec = x_pixel_vec;
            YPixelVec = y_pixel_vec;

            LLVector3 width_vec = x_pixel_vec * mWidth;
            LLVector3 height_vec = y_pixel_vec * mHeight;
            mRadius = (width_vec + height_vec).magVec() * 0.5f;

            RenderPosition = mPositionAgent;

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
                y_offset -= mTextSegments[i].LineHeight - 1f; // correction factor to match legacy font metrics
                SegmentBaselines.Add(y_offset);
            }
            return true;
        }
    }

    public sealed class LLHUDTextList
    {
        public readonly List<LLHUDText> sTextObjects = new();
        public readonly List<LLHUDText> sVisibleTextObjects = new();
        public readonly List<LLHUDText> sVisibleHUDTextObjects = new();

        public void add(LLHUDText text) => sTextObjects.Add(text);
        public void remove(LLHUDText text) => sTextObjects.Remove(text);

        public void updateAll(INameTagHost camera)
        {
            sVisibleTextObjects.Clear();
            sVisibleHUDTextObjects.Clear();
            foreach (LLHUDText text in sTextObjects)
            {
                text.updateSize();
                text.updateVisibility(camera, this);
            }
            sVisibleTextObjects.Sort(FurtherAway);
            sVisibleHUDTextObjects.Sort(FurtherAway);
        }

        private static int FurtherAway(LLHUDText lhs, LLHUDText rhs) => rhs.mLastDistance.CompareTo(lhs.mLastDistance);
    }
}
