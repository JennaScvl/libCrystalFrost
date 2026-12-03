// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

namespace CrystalFrost.Runtime.UI.Layout
{
    public class LLScriptEditor : LLTextEditor
    {
        public const int UI_TEXTEDITOR_LINE_NUMBER_MARGIN = 40;

        public bool ShowLineNumbers { get; private set; }

        protected internal override void Construct()
        {
            base.Construct();
            if (string.IsNullOrEmpty(PS("valign", "")))
            {
                mVAlign = VAlignment.Top;
            }
            ShowLineNumbers = PB("show_line_numbers", true);
            if (ShowLineNumbers)
            {
                mHPad += UI_TEXTEDITOR_LINE_NUMBER_MARGIN;
                UpdateRects();
            }
        }
    }

    public sealed class FSLSLPreProcViewer : LLScriptEditor
    {
    }

    public sealed class LLLoadingIndicator : LLUICtrl
    {
    }
}
