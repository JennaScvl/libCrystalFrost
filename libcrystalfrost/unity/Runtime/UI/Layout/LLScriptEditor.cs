// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of the script editors and their panel's widgets (panel_script_ed.xml):
// newview/llscripteditor.cpp (LLScriptEditor, "script_editor": an LLTextEditor with a line number margin),
// newview/fslslpreprocviewer.cpp (FSLSLPreProcViewer, "fs_lsl_preproc_viewer": the preprocessed script's view) and
// llui/llloadingindicator.cpp (LLLoadingIndicator, "loading_indicator": the compile indicator). The library publishes
// their text and state (port/cf_preview_model.h).

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLScriptEditor.</summary>
    public class LLScriptEditor : LLTextEditor
    {
        // <FS:Ansariel> FIRE-23047: Increase width of line number column (llscripteditor.cpp)
        public const int UI_TEXTEDITOR_LINE_NUMBER_MARGIN = 40;

        /// <summary>show_line_numbers (script_editor.xml: true): the line numbers' column left of the text.</summary>
        public bool ShowLineNumbers { get; private set; }

        /// <summary>LLScriptEditor::LLScriptEditor: the line numbers' margin widens the horizontal pad.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            // llui lays a script editor's lines out from the top when its XUI gives no valign (xui_check of
            // floater_script_ed_prefs.xml's "Script Preview" and of panel_script_ed.xml's "Script Editor": llui's
            // lines start below the visible top and no scroll bars show; with no alignment the document would be
            // taller than the view by the lines' height).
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

    /// <summary>FSLSLPreProcViewer: a read-only LLScriptEditor (no geometry of its own).</summary>
    public sealed class FSLSLPreProcViewer : LLScriptEditor
    {
    }

    /// <summary>LLLoadingIndicator: images drawn in turn (no children).</summary>
    public sealed class LLLoadingIndicator : LLUICtrl
    {
    }
}
