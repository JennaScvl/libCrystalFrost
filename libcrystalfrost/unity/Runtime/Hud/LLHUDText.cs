// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llhudtext.cpp (LLHUDText: addLine's
// wrap, updateSize, updateVisibility, updateAll, getMaxLines and the placement and fade half of render / renderText)
// and indra/llrender/llfontgl.cpp (maxDrawableChars, WORD_BOUNDARY_IF_POSSIBLE).

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Hud
{
    /// <summary>
    /// LLHUDText's layout for one object's llSetText hover text: the wrapped segments, where the text is, how faded,
    /// and whether it shows. The library sends the text already through LLHUDText::setString()'s RLVa filters, its
    /// colour, its anchor (LLViewerObject::updateText()) and the fade preferences (CF_EVENT_HOVER_TEXT). The renderer
    /// wraps the text with <see cref="setString"/> (giving its font's widths), runs <see cref="LLHUDTextList.updateAll"/>
    /// once a frame, then <see cref="renderText"/> per text in <see cref="LLHUDTextList.sVisibleTextObjects"/> (or
    /// <see cref="LLHUDTextList.sVisibleHUDTextObjects"/>) order, and draws what it computed.
    /// Positions on a HUD attachment are HUD space; their pixel vectors are the HUD's (<see cref="HudPixelVectors"/>).
    /// CF-CUT (user's choice, 2026-11-28): FIRE-35019 hover highlight (FSHudTextUseHoverHighlight) and the background
    /// plate (FSHudTextShowBackground / FSHudTextBackgroundOpacity). The text's drop shadow is the renderer's 1-pixel
    /// outline. Debug text / beacons (no source object) are not sent.
    /// </summary>
    public sealed class LLHUDText
    {
        public const float HORIZONTAL_PADDING = 15f;
        public const float VERTICAL_PADDING = 12f;
        public const float BUFFER_SIZE = 2f;
        public const float HUD_TEXT_MAX_WIDTH = 190f;
        public const float HUD_TEXT_MAX_WIDTH_NO_BUBBLE = 1000f;
        public const float MAX_DRAW_DISTANCE = 300f;

        /// <summary>One wrapped segment: its text and metrics in the text's font (UI pixels).</summary>
        public struct Segment
        {
            public string Text;
            /// <summary>LLFontGL::getLineHeight().</summary>
            public float LineHeight;
            /// <summary>LLHUDTextSegment::getWidth(font).</summary>
            public float Width;
            /// <summary>LLHUDTextSegment::isBlank(): no character other than white space.</summary>
            public bool IsBlank;
        }

        // ---- set by the source (initHudText / setColor / setString / updateText) ----

        /// <summary>setPositionAgent() (LLViewerObject::updateText(): the render position + 0.6 x scale z).</summary>
        public LLVector3 mPositionGlobal;
        /// <summary>mSourceObject->getVObjRadius().</summary>
        public float mSourceRadius;
        /// <summary>setColor(): llSetText's colour and alpha (r, g, b, a).</summary>
        public float mColorR = 1f, mColorG = 1f, mColorB = 1f, mColorA = 1f;
        public readonly List<Segment> mTextSegments = new();
        /// <summary>initHudText(): setMaxLines(-1), unlimited.</summary>
        public int mMaxLines = -1;
        public bool mDoFade = true;
        /// <summary>FSHudTextFadeDistance / FSHudTextFadeRange (FIRE-17393).</summary>
        public float mFadeDistance = 8f;
        public float mFadeRange = 4f;
        /// <summary>PrimTextMaxDrawDistance (the library clamps it).</summary>
        public float mMaxDrawDistance = MAX_DRAW_DISTANCE;
        /// <summary>setOnHUDAttachment(isHUDAttachment()).</summary>
        public bool mOnHUDAttachment;
        /// <summary>setHidden(): an attachment of a muted avatar.</summary>
        public bool mHidden;

        // ---- layout state ----

        public LLVector3 mPositionAgent;
        public float mLastDistance;
        public bool mVisible;
        public float mWidth;
        public float mHeight;
        public float mRadius = 0.1f;

        // ---- what renderText() computed this frame ----

        /// <summary>Where the text is drawn (mPositionAgent: there is no screen offset for hover text).</summary>
        public LLVector3 RenderPosition;
        /// <summary>One UI pixel right and up, in world (or HUD) units.</summary>
        public LLVector3 XPixelVec, YPixelVec;
        /// <summary>The fade by distance (1 when nearer than mFadeDistance).</summary>
        public float AlphaFactor;
        /// <summary>The first segment drawn (getMaxLines()).</summary>
        public int StartSegment;
        /// <summary>Each drawn segment's baseline height over <see cref="RenderPosition"/> (pixels), indexed like
        /// <see cref="mTextSegments"/>; each is centred on x = 0 (ALIGN_TEXT_CENTER).</summary>
        public readonly List<float> SegmentBaselines = new();
        /// <summary>Each drawn segment's colour alpha (mColor's alpha x AlphaFactor).</summary>
        public float TextAlpha;

        /// <summary>
        /// setString() after the library's RLVa filtering, i.e. addLine(text, mColor): split at \r and \n, each line
        /// wrapped at HUD_TEXT_MAX_WIDTH_NO_BUBBLE pixels on word boundaries where possible.
        /// <paramref name="width"/> is the font's width of a string (LLFontGL::getWidthF32), <paramref name="lineHeight"/>
        /// its getLineHeight().
        /// </summary>
        public void setString(string text_utf8, Func<string, float> width, float lineHeight)
        {
            mTextSegments.Clear();
            if (string.IsNullOrEmpty(text_utf8))
            {
                return;
            }
            // boost::char_separator("\r\n"): empty tokens are dropped
            foreach (string token in text_utf8.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                int line_length = 0;
                do
                {
                    string rest = token.Substring(line_length);
                    int segment_length = maxDrawableChars(rest, HUD_TEXT_MAX_WIDTH_NO_BUBBLE, width);
                    if (segment_length <= 0)
                    {
                        segment_length = 1;   // CF: a glyph wider than the line would loop forever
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

        /// <summary>LLFontGL::maxDrawableChars(wchars, max_pixels, len, WORD_BOUNDARY_IF_POSSIBLE), with the widths of
        /// growing prefixes standing in for per-glyph advances and kerning.</summary>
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

        /// <summary>llstring.cpp iswindividual(): characters that are words by themselves (CJK ideographs, kana,
        /// hangul and their punctuation).</summary>
        private static bool iswindividual(char c) =>
            (c >= '　' && c <= '鿿') || (c >= '가' && c <= '힯') || (c >= '豈' && c <= '﫿')
            || (c >= '＀' && c <= '￯');

        /// <summary>getMaxLines(): mMaxLines (the level of detail is commented out in Firestorm).</summary>
        public int getMaxLines() => mMaxLines;

        private int startSegment()
        {
            int max_lines = getMaxLines();
            return max_lines < 0 ? 0 : Math.Max(0, mTextSegments.Count - max_lines);
        }

        /// <summary>updateSize(): the text's box in pixels (the background's extents are CF-CUT).</summary>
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

        /// <summary>The pixel vectors on a HUD attachment, as llhudrender.cpp hud_render_text(orthographic) lays glyphs
        /// out: one pixel = 1 / getWorldViewHeightScaled() along the HUD's right (SL -y) and up (SL z) axes, given in the
        /// frame the host gives HUD positions in.</summary>
        public static void HudPixelVectors(LLVector3 hudRight, LLVector3 hudUp, int worldViewHeightScaled,
                                           out LLVector3 x_pixel_vec, out LLVector3 y_pixel_vec)
        {
            float h = Math.Max(1, worldViewHeightScaled);
            x_pixel_vec = hudRight / h;
            y_pixel_vec = hudUp / h;
        }

        /// <summary>updateVisibility(): in-world texts are pushed toward the camera by the object's radius, faded out
        /// past mFadeDistance + mFadeRange, cut past PrimTextMaxDrawDistance and off screen. HUD texts always show.</summary>
        internal void updateVisibility(INameTagHost camera, LLHUDTextList list)
        {
            // (mSourceObject->updateText(): the renderer set the anchor before updateAll)
            mPositionAgent = mPositionGlobal;

            // for now, all text on hud objects is visible
            if (mOnHUDAttachment)
            {
                mVisible = true;
                list.sVisibleHUDTextObjects.Add(this);
                mLastDistance = mPositionAgent.X;   // CF: the host's HUD frame keeps SL's depth axis as x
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

            LLVector3 render_position = mPositionAgent;   // + mPositionOffset (always zero for hover text)

            if (!camera.SphereInFrustum(render_position, mRadius))
            {
                mVisible = false;
                return;
            }

            mVisible = true;
            list.sVisibleTextObjects.Add(this);
        }

        /// <summary>
        /// render() / renderText()'s placement and fade: false when nothing is drawn (hidden, not visible, faded under
        /// 0.01, or a single blank segment). Otherwise fills <see cref="RenderPosition"/>, the pixel vectors,
        /// <see cref="AlphaFactor"/>, <see cref="TextAlpha"/> and the segments' baselines. In-world texts are
        /// depth-tested (GL_LEQUAL, no depth write); HUD texts are not. Pass the HUD's pixel vectors for HUD texts.
        /// </summary>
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
                // FIRE-17393: Control HUD text fading by options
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
            //If there is only 1 string and it is blank, don't render
            if (mTextSegments.Count == 1 && mTextSegments[0].IsBlank)
            {
                return false;
            }
            AlphaFactor = alpha_factor;
            TextAlpha = mColorA * alpha_factor;

            // ALIGN_VERT_TOP (initHudText)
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

    /// <summary>LLHUDText's sTextObjects, sVisibleTextObjects / sVisibleHUDTextObjects and updateAll().</summary>
    public sealed class LLHUDTextList
    {
        public readonly List<LLHUDText> sTextObjects = new();
        public readonly List<LLHUDText> sVisibleTextObjects = new();
        public readonly List<LLHUDText> sVisibleHUDTextObjects = new();

        public void add(LLHUDText text) => sTextObjects.Add(text);
        public void remove(LLHUDText text) => sTextObjects.Remove(text);

        /// <summary>updateAll(): sizes and visibility, then both visible sets sorted back to front
        /// (lltextobject_further_away).</summary>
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
