// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// The geometry of llui's sliders: LLSliderCtrl (llsliderctrl.cpp: the label, the bar, the value text or editor it
// makes in its constructor, and updateSliderRect) and LLSlider (llslider.cpp: setValue's rounding, updateThumbRect,
// the track rectangle draw() uses, and the value a drag gives in handleHover). The thumb image's size is the
// renderer's (llui reads it from the image; the caller passes it).

using System;
using System.Globalization;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLF32UICtrl's parameters (llf32uictrl.h: min_val 0, max_val 1, increment 0.1).</summary>
    internal static class LLF32Params
    {
        public static float Get(LLUICtrl ctrl, string key, float fallback)
        {
            string s = ctrl.PS(key, null);
            return s != null && float.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out float v) ? v : fallback;
        }
    }

    /// <summary>LLSlider ("slider_bar"): a horizontal or vertical bar with a thumb.</summary>
    public class LLSlider : LLUICtrl
    {
        public const int DefaultThumbSize = 16;    // LLSlider::updateThumbRect's DEFAULT_THUMB_SIZE

        public float MinValue { get; private set; }
        public float MaxValue { get; private set; } = 1f;
        public float Increment { get; private set; } = 0.1f;
        /// <summary>The value Ctrl+click resets to (LLUICtrl's initial value).</summary>
        public float ResetValue { get; private set; }
        public bool Vertical { get; private set; }
        public float Value { get; private set; }

        public string ThumbImage => PS("thumb_image");
        public string ThumbImagePressed => PS("thumb_image_pressed");
        public string ThumbImageDisabled => PS("thumb_image_disabled");
        public string TrackImage => Vertical ? PS("track_image_vertical") : PS("track_image_horizontal");
        public string TrackHighlightImage => Vertical ? PS("track_highlight_vertical_image") : PS("track_highlight_horizontal_image");

        protected internal override void Construct()
        {
            MinValue = LLF32Params.Get(this, "min_val", 0f);
            MaxValue = LLF32Params.Get(this, "max_val", 1f);
            Increment = LLF32Params.Get(this, "increment", 0.1f);
            Vertical = PS("orientation", "horizontal") != "horizontal";
            ResetValue = LLF32Params.Get(this, "initial_value", 0f);
            // LLSlider::LLSlider: mViewModel->setValue(p.initial_value) ... setValue(getValueF32())
            Value = ResetValue;
            SetValue(Value);
        }

        /// <summary>LLSlider::setValue: clamped to the range and rounded to the increment (biased down).</summary>
        public void SetValue(float value)
        {
            value = LLMath.Clamp(value, MinValue, MaxValue);

            // Round to nearest increment (bias towards rounding down)
            value -= MinValue;
            value += Increment / 2.0001f;
            value -= value % Increment;     // fmod
            value += MinValue;

            if (Value != value)
            {
                Value = value;
                Touch();
            }
        }

        /// <summary>LLSlider::updateThumbRect, for a thumb image of that size (0: DEFAULT_THUMB_SIZE).</summary>
        public LLRect ThumbRect(int thumbWidth = 0, int thumbHeight = 0)
        {
            if (thumbWidth <= 0)
            {
                thumbWidth = DefaultThumbSize;
            }
            if (thumbHeight <= 0)
            {
                thumbHeight = DefaultThumbSize;
            }
            float t = (Value - MinValue) / (MaxValue - MinValue);
            LLRect thumb;
            if (!Vertical)
            {
                int leftEdge = thumbWidth / 2;
                int rightEdge = Rect.Width - (thumbWidth / 2);

                int x = leftEdge + (int)(t * (rightEdge - leftEdge));
                thumb.Left = x - (thumbWidth / 2);
                thumb.Right = thumb.Left + thumbWidth;
                thumb.Bottom = LocalRect.Height / 2 - (thumbHeight / 2);    // getLocalRect().getCenterY()
                thumb.Top = thumb.Bottom + thumbHeight;
            }
            else
            {
                int topEdge = thumbHeight / 2;
                int bottomEdge = Rect.Height - (thumbHeight / 2);

                int y = topEdge + (int)(t * (bottomEdge - topEdge));
                thumb.Left = LocalRect.Width / 2 - (thumbWidth / 2);         // getLocalRect().getCenterX()
                thumb.Right = thumb.Left + thumbWidth;
                thumb.Bottom = y - (thumbHeight / 2);
                thumb.Top = thumb.Bottom + thumbHeight;
            }
            return thumb;
        }

        /// <summary>LLSlider::draw: the track's rectangle (for a thumb and a track image of those sizes).</summary>
        public LLRect TrackRect(int thumbWidth, int trackWidth, int trackHeight)
        {
            if (!Vertical)
            {
                int centerY = LocalRect.Height / 2;
                return new LLRect(thumbWidth / 2, centerY + (trackHeight / 2), Rect.Width - thumbWidth / 2,
                                  centerY - (trackHeight / 2));
            }
            int centerX = LocalRect.Width / 2;
            return new LLRect(centerX - (trackWidth / 2), Rect.Height, centerX + (trackWidth / 2), 0);
        }

        /// <summary>
        /// LLSlider::handleMouseDown: the offset of the mouse from the thumb's centre when it went down on the thumb
        /// (0 elsewhere), which handleHover keeps while dragging.
        /// </summary>
        public int MouseOffset(int x, int y, int thumbWidth = 0, int thumbHeight = 0)
        {
            if (thumbWidth <= 0)
            {
                thumbWidth = DefaultThumbSize;
            }
            if (thumbHeight <= 0)
            {
                thumbHeight = DefaultThumbSize;
            }
            LLRect thumb = ThumbRect(thumbWidth, thumbHeight);
            if (thumb.PointInRect(x, y))
            {
                return !Vertical ? (thumb.Left + thumbWidth / 2) - x : (thumb.Bottom + thumbHeight / 2) - y;
            }
            return 0;
        }

        /// <summary>LLSlider::handleHover while dragging: the value at the mouse (before setValue's rounding).</summary>
        public float ValueAt(int x, int y, int mouseOffset, int thumbWidth = 0, int thumbHeight = 0)
        {
            if (thumbWidth <= 0)
            {
                thumbWidth = DefaultThumbSize;
            }
            if (thumbHeight <= 0)
            {
                thumbHeight = DefaultThumbSize;
            }
            float t;
            if (!Vertical)
            {
                int thumbHalfWidth = thumbWidth / 2;
                int leftEdge = thumbHalfWidth;
                int rightEdge = Rect.Width - thumbHalfWidth;

                x += mouseOffset;
                x = LLMath.Clamp(x, leftEdge, rightEdge);

                t = (float)(x - leftEdge) / (rightEdge - leftEdge);
            }
            else
            {
                int thumbHalfHeight = thumbHeight / 2;
                int topEdge = thumbHalfHeight;
                int bottomEdge = Rect.Height - thumbHalfHeight;

                y += mouseOffset;
                y = LLMath.Clamp(y, topEdge, bottomEdge);

                t = (float)(y - topEdge) / (bottomEdge - topEdge);
            }
            return t * (MaxValue - MinValue) + MinValue;
        }
    }

    /// <summary>LLSliderCtrl ("slider"): an optional label, the bar ("slider_bar") and an optional value text or editor.</summary>
    public class LLSliderCtrl : LLUICtrl
    {
        private static readonly string[] RectKeys = { "left", "right", "top", "bottom", "width", "height" };

        public LLTextBox LabelBox { get; private set; }
        public LLSlider Slider { get; private set; }
        public LLLineEditor Editor { get; private set; }
        public LLTextBox TextBox { get; private set; }

        /// <summary>LLSliderCtrl::Params::decimal_digits (3).</summary>
        public int Precision => P("decimal_digits", 3);

        private bool BlockProvided(string block)
        {
            foreach (string k in RectKeys)
            {
                if (Provided(block + k))
                {
                    return true;
                }
            }
            return false;
        }

        /// <summary>LLSliderCtrl::LLSliderCtrl.</summary>
        protected internal override void Construct()
        {
            int top = Rect.Height;
            int bottom = 0;
            int left = 0;

            int labelWidth = P("label_width");
            int textWidth = P("text_width");
            string font = Font;
            LLUIContext ui = UiOrDefault;

            // Label
            string label = LabelParam;
            if (!string.IsNullOrEmpty(label))
            {
                if (!Provided("label_width"))
                {
                    labelWidth = ui.TextWidth(label, font);
                }
                var labelRect = new LLRect(left, top, labelWidth, bottom);
                var lp = new LLUIParams("text");
                lp.From(Node, "slider_label.");
                if (!BlockProvided("slider_label."))
                {
                    lp.Rect = labelRect;
                }
                if (!lp.Has("font"))
                {
                    lp.Set("font", font);
                }
                lp.Set("value", label);
                LabelBox = LLUIFactory.Create<LLTextBox>(lp, Ui);
                AddChild(LabelBox);
            }

            bool showText = PB("show_text");
            if (showText && !Provided("text_width"))
            {
                float maxValue = LLF32Params.Get(this, "max_val", 1f);
                float minValue = LLF32Params.Get(this, "min_val", 0f);
                float increment = LLF32Params.Get(this, "increment", 0.1f);
                // calculate the size of the text box (log max_value is number of digits - 1 so plus 1)
                if (maxValue != 0f)
                {
                    textWidth = ui.TextWidth("0", font) * ((int)Math.Log10(maxValue) + Precision + 1);
                }

                if (increment < 1.0f)
                {
                    textWidth += ui.TextWidth(".", font); // (mostly) take account of decimal point in value
                }

                if (minValue < 0.0f || maxValue < 0.0f)
                {
                    textWidth += ui.TextWidth("-", font); // (mostly) take account of minus sign
                }

                // padding to make things look nicer
                textWidth += 8;
            }

            int textLeft = Rect.Width - textWidth;
            int sliderctrlSpacing = ui.Settings.UISliderctrlSpacing;

            int sliderRight = Rect.Width;
            if (showText)
            {
                sliderRight = textLeft - sliderctrlSpacing;
            }

            int sliderLeft = labelWidth != 0 ? labelWidth + sliderctrlSpacing : 0;
            var sp = new LLUIParams("slider_bar") { Name = "slider_bar" };
            sp.From(Node, "slider_bar.");
            if (!BlockProvided("slider_bar."))
            {
                sp.Rect = new LLRect(sliderLeft, top, sliderRight, bottom);
            }
            // the bar takes the control's value parameters unless its block has its own
            foreach (string k in new[] { "initial_value", "min_val", "max_val", "increment", "orientation" })
            {
                if (!sp.Has(k) && Provided(k))
                {
                    sp.Set(k, PS(k));
                }
            }
            Slider = LLUIFactory.Create<LLSlider>(sp, Ui);
            AddChild(Slider);

            if (showText)
            {
                var textRect = new LLRect(textLeft, top, Rect.Width, bottom);
                if (PB("can_edit_text"))
                {
                    var ep = new LLUIParams("line_editor");
                    ep.From(Node, "value_editor.");
                    if (!BlockProvided("value_editor."))
                    {
                        ep.Rect = textRect;
                    }
                    if (!ep.Has("font"))
                    {
                        ep.Set("font", font);
                    }
                    Editor = LLUIFactory.Create<LLLineEditor>(ep, Ui);
                    AddChild(Editor);
                }
                else
                {
                    var tp = new LLUIParams("text");
                    tp.From(Node, "value_text.");
                    if (!BlockProvided("value_text."))
                    {
                        tp.Rect = textRect;
                    }
                    if (!tp.Has("font"))
                    {
                        tp.Set("font", font);
                    }
                    TextBox = LLUIFactory.Create<LLTextBox>(tp, Ui);
                    AddChild(TextBox);
                }
            }
        }

        public float Value => Slider != null ? Slider.Value : 0f;

        /// <summary>LLSliderCtrl::setValue (the bar's value).</summary>
        public void SetValue(float value) => Slider?.SetValue(value);

        /// <summary>LLSliderCtrl::setRect.</summary>
        public override void SetRect(LLRect rect)
        {
            base.SetRect(rect);
            UpdateSliderRect();
        }

        /// <summary>LLSliderCtrl::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);
            UpdateSliderRect();
        }

        /// <summary>LLSliderCtrl::updateSliderRect.</summary>
        private void UpdateSliderRect()
        {
            if (Slider == null)
            {
                return;     // being constructed
            }
            int right = Rect.Width;
            int top = Rect.Height;
            int bottom = 0;
            int left = 0;
            int sliderctrlSpacing = UiOrDefault.Settings.UISliderctrlSpacing;
            if (Editor != null)
            {
                LLRect editorRect = Editor.Rect;
                int editorWidth = editorRect.Width;
                editorRect.Right = right;
                editorRect.Left = right - editorWidth;
                Editor.SetRect(editorRect);

                right -= editorWidth + sliderctrlSpacing;
            }
            if (TextBox != null)
            {
                right -= TextBox.Rect.Width + sliderctrlSpacing;
            }
            if (LabelBox != null)
            {
                left += LabelBox.Rect.Width + sliderctrlSpacing;
            }

            Slider.SetRect(new LLRect(left, top, right, bottom));
        }
    }
}
