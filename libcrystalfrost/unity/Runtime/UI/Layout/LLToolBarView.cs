// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// The geometry of newview's lltoolbarview.cpp (LLToolBarView::draw): each toolbar's holder panel takes the
// toolbar's girth, and a holder shows only while its toolbar has buttons (the bottom one per FSHideBottomOnEmpty
// <FS:Ansariel> FIRE-5141), or while a toolbar button is being dragged. Commands, loading and saving the toolbars
// are the library's.

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLToolBarView : LLView
    {
        public LLToolBar Left { get; private set; }
        public LLToolBar Right { get; private set; }
        public LLToolBar Bottom { get; private set; }

        /// <summary>mShowToolbars (LLToolBarView::setToolBarsVisible).</summary>
        public bool ShowToolbars = true;
        /// <summary>!mHideBottomOnEmpty is FIRE-5141's "keep the bottom bar": the library's toolbar model sends it.</summary>
        public bool HideBottomOnEmpty;
        /// <summary>isToolDragged(): a toolbar button is being dragged (the drop zones show).</summary>
        public bool ToolDragged;

        /// <summary>LLToolBarView::postBuild: the three toolbars.</summary>
        protected internal override void OnPostBuild() => PostBuild();

        public void PostBuild()
        {
            Left = FindChild<LLToolBar>("toolbar_left");
            Right = FindChild<LLToolBar>("toolbar_right");
            Bottom = FindChild<LLToolBar>("toolbar_bottom");
        }

        public LLToolBar Toolbar(ToolBarSide side) => side switch
        {
            ToolBarSide.Left => Left,
            ToolBarSide.Right => Right,
            _ => Bottom,
        };

        protected internal override void DrawLayout()
        {
            // LLToolBarView::draw
            foreach (LLToolBar toolbar in new[] { Left, Right, Bottom })
            {
                if (toolbar == null || toolbar.Parent == null)
                {
                    continue;
                }
                LLView parent = toolbar.Parent;
                if (toolbar.Orientation == EOrientation.Horizontal)
                {
                    parent.Reshape(parent.Rect.Width, toolbar.Rect.Height);
                }
                else
                {
                    parent.Reshape(toolbar.Rect.Width, parent.Rect.Height);
                }
            }
            foreach (LLToolBar toolbar in new[] { Left, Right, Bottom })
            {
                if (toolbar == null || toolbar.Parent == null)
                {
                    continue;
                }
                bool hasButtons = toolbar.Buttons.Count > 0;
                toolbar.Parent.SetVisible(ShowToolbars
                                          && ((toolbar == Bottom && !HideBottomOnEmpty) || hasButtons || ToolDragged));
            }
            base.DrawLayout();
        }
    }
}
