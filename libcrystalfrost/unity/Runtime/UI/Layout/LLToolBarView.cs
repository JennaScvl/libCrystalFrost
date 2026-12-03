// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLToolBarView : LLView
    {
        public LLToolBar Left { get; private set; }
        public LLToolBar Right { get; private set; }
        public LLToolBar Bottom { get; private set; }

        public bool ShowToolbars = true;
        public bool HideBottomOnEmpty;
        public bool ToolDragged;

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
