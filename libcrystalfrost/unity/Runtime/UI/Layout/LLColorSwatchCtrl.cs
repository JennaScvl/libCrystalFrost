// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of newview's llcolorswatch.cpp (LLColorSwatchCtrl; the library's port is
// port/llcolorswatch.cpp): the caption under the swatch, the border around it, and the swatch's own rectangle that
// draw() fills with the colour.

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLColorSwatchCtrl.</summary>
    public sealed class LLColorSwatchCtrl : LLUICtrl
    {
        private const int BTN_HEIGHT_SMALL = 23;

        private int mLabelWidth;
        private int mLabelHeight;

        public LLTextBox Caption { get; private set; }
        public LLViewBorder Border { get; private set; }

        /// <summary>LLColorSwatchCtrl::mValid (setValid): false draws the fallback image, or grey with an X.</summary>
        public bool Valid = true;

        /// <summary>LLColorSwatchCtrl::mFallbackImage (setFallbackImage): drawn when not valid.</summary>
        public string FallbackImage;

        /// <summary>The "color" parameter (LLColorSwatchCtrl::Params::color, default white).</summary>
        public string ColorParam => PS("color", "1 1 1 1");

        /// <summary>LLColorSwatchCtrl::LLColorSwatchCtrl.</summary>
        protected internal override void Construct()
        {
            mLabelWidth = P("label_width", -1);
            mLabelHeight = P("label_height", -1);

            var tp = new LLUIParams("text");
            // use custom label height if it is provided
            mLabelHeight = mLabelHeight != -1 ? mLabelHeight : BTN_HEIGHT_SMALL;
            // label_width is specified, not -1
            if (mLabelWidth != -1)
            {
                tp.Rect = new LLRect(0, mLabelHeight, mLabelWidth, 0);
            }
            else
            {
                tp.Rect = new LLRect(0, mLabelHeight, Rect.Width, 0);
            }
            tp.Set("value", LabelParam);
            tp.From(Node, "caption_text.");
            Caption = LLUIFactory.Create<LLTextBox>(tp, Ui);
            AddChild(Caption);

            LLRect borderRect = LocalRect;
            borderRect.Top -= 1;
            borderRect.Right -= 1;
            borderRect.Bottom += mLabelHeight;

            var bp = new LLUIParams("view_border") { Rect = borderRect };
            bp.From(Node, "border.");
            Border = LLUIFactory.Create<LLViewBorder>(bp, Ui);
            AddChild(Border);
        }

        /// <summary>LLColorSwatchCtrl::draw: the swatch (gl_border's interior) above the caption.</summary>
        public LLRect SwatchRect
        {
            get
            {
                var glBorder = new LLRect(0, Rect.Height, Rect.Width, mLabelHeight);
                LLRect interior = glBorder;
                interior.Stretch(-1);
                return interior;
            }
        }

        /// <summary>LLColorSwatchCtrl::draw: the border shows unless the fallback image replaces the colour.</summary>
        protected internal override void DrawLayout()
        {
            bool showBorderCtrl = Valid || string.IsNullOrEmpty(FallbackImage);
            Border.SetVisible(showBorderCtrl);
            base.DrawLayout();
        }
    }
}
