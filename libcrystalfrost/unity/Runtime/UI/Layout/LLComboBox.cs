// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llcombobox.cpp (LLComboBox): its button, its drop-down list ("ComboBox") and, with
// allow_text_entry, its text entry; the list's rectangle when shown (showList). The renderer draws them, shows the
// list on a click (ShowList / HideList) and sends the chosen row back.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLComboBox.</summary>
    public class LLComboBox : LLUICtrl
    {
        private const int MAX_COMBO_WIDTH = 500;
        protected const int BTN_DROP_SHADOW = 2;

        private bool mAllowTextEntry;
        private bool mListBelow = true;
        private string mLabel = "";
        private string mArrowImage;
        private int mLastSelectedIndex = -1;

        public LLButton Button { get; private set; }
        public LLScrollListCtrl List { get; private set; }
        /// <summary>The text entry (allow_text_entry), else null.</summary>
        public LLLineEditor TextEntry { get; protected set; }
        public bool AllowTextEntry => mAllowTextEntry;
        public int CurrentIndex => mLastSelectedIndex;

        /// <summary>LLComboBox::LLComboBox.</summary>
        protected internal override void Construct()
        {
            mAllowTextEntry = AllowTextEntryParam;
            mListBelow = PS("list_position", "below") != "above";
            mLabel = LabelParam;

            // Text label button
            string block = mAllowTextEntry ? "combo_button." : "drop_down_button.";
            var bp = new LLUIParams("button")
            {
                Rect = Rect,
                FollowsFlags = Follows.Left | Follows.Bottom | Follows.Right,
            };
            if (mAllowTextEntry)
            {
                bp.Set("pad_right", 2);
            }
            bp.From(Node, block);
            mArrowImage = bp.Get("image_unselected");
            Button = LLUIFactory.Create<LLButton>(bp, Ui);
            AddChild(Button);

            var lp = new LLUIParams("scroll_list") { Name = "ComboBox", Visible = false };
            lp.Set("commit_on_keyboard_movement", false).Set("draw_stripes", false);
            lp.From(Node, "combo_list.");
            List = LLUIFactory.Create<LLScrollListCtrl>(lp, Ui);
            AddChild(List);

            foreach (XuiParam item in Node.Params)
            {
                string tag = item.Tag;
                int dot = tag.LastIndexOf('.');
                string last = dot >= 0 ? tag.Substring(dot + 1) : tag;
                if (last != "item" && last != "combo_item")
                {
                    continue;
                }
                var row = new LLScrollListItem { Value = item.Get("value", item.Text) };
                if (item.Attrs.ContainsKey("label"))
                {
                    row.Cells.Add(new LLScrollListCell { Value = item.Get("label") });
                }
                List.AddRow(row);
            }

            CreateLineEditor();
        }

        /// <summary>LLComboBox::Params::allow_text_entry.</summary>
        protected virtual bool AllowTextEntryParam => PB("allow_text_entry");

        /// <summary>LLComboBox::initFromParams.</summary>
        protected internal override void InitFromParams()
        {
            base.InitFromParams();
            if (!mAllowTextEntry && string.IsNullOrEmpty(mLabel))
            {
                SetCurrentByIndex(0);
            }
        }

        protected int ArrowWidth => UiOrDefault.ImageSize(mArrowImage).width;

        /// <summary>LLComboBox::createLineEditor.</summary>
        private void CreateLineEditor()
        {
            LLRect rect = LocalRect;
            if (mAllowTextEntry)
            {
                int arrowWidth = ArrowWidth;
                int shadowSize = BTN_DROP_SHADOW;
                Button.SetRect(new LLRect(Rect.Width - Math.Max(8, arrowWidth) - 2 * shadowSize, rect.Top, rect.Right, rect.Bottom));
                var textEntryRect = new LLRect(0, Rect.Height, Rect.Width, 0);
                textEntryRect.Right -= Math.Max(8, arrowWidth) + 2 * BTN_DROP_SHADOW;
                // clear label on button
                string curLabel = Button.LabelSelected;
                var ep = new LLUIParams("line_editor")
                {
                    Rect = textEntryRect,
                    FollowsFlags = Follows.All,
                };
                ep.Set("default_text", "").Set("commit_on_focus_lost", false).Set("label", mLabel);
                ep.From(Node, "combo_editor.");
                TextEntry = LLUIFactory.Create<LLLineEditor>(ep, Ui);
                TextEntry.Text = curLabel;
                AddChild(TextEntry);

                // clear label on button
                SetLabel("");
                Button.Follows = Follows.Bottom | Follows.Top | Follows.Right;
            }
            else
            {
                Button.SetRect(rect);
                Button.SetLabel(mLabel);
            }
        }

        /// <summary>LLComboBox::setLabel.</summary>
        public void SetLabel(string name)
        {
            if (TextEntry != null)
            {
                TextEntry.Text = name ?? "";
                TextEntry.Touch();
            }
            if (!mAllowTextEntry)
            {
                Button.SetLabel(name);
            }
        }

        /// <summary>LLComboBox::add (a simple text item).</summary>
        public void Add(string name)
        {
            List.AddSimpleElement(name);
            if (!mAllowTextEntry && string.IsNullOrEmpty(mLabel))
            {
                SetCurrentByIndex(mLastSelectedIndex < 0 ? 0 : mLastSelectedIndex);
            }
        }

        /// <summary>LLComboBox::setCurrentByIndex: the button shows the item's label.</summary>
        public bool SetCurrentByIndex(int index)
        {
            if (index < 0 || index >= List.ItemCount || !List.Items[index].Enabled)
            {
                return false;
            }
            for (int i = 0; i < List.ItemCount; i++)
            {
                List.Items[i].Selected = i == index;
            }
            LLScrollListItem item = List.Items[index];
            string label = item.Cells.Count > 0 && item.Cells[0] != null ? item.Cells[0].Value : item.Value;
            if (TextEntry != null)
            {
                TextEntry.Text = label;
                TextEntry.Touch();
            }
            if (!mAllowTextEntry)
            {
                Button.SetLabel(label);
            }
            mLastSelectedIndex = index;
            return true;
        }

        /// <summary>LLComboBox::setButtonVisible.</summary>
        public void SetButtonVisible(bool visible)
        {
            Button.SetVisible(visible);
            if (TextEntry != null)
            {
                var textEntryRect = new LLRect(0, Rect.Height, Rect.Width, 0);
                if (visible)
                {
                    textEntryRect.Right -= Math.Max(8, ArrowWidth) + 2 * BTN_DROP_SHADOW;
                }
                TextEntry.Reshape(textEntryRect.Width, textEntryRect.Height, true);
            }
        }

        public bool IsListShown => List.Visible;

        /// <summary>
        /// LLComboBox::showList: fits the list to its rows and places it below (or above) the combo box, kept on
        /// screen. <paramref name="rootViewLocal"/> is the window's rectangle in this combo box's coordinates
        /// (LLView::localRectToOtherView of the root view); <paramref name="windowHeight"/> the window's height in
        /// UI pixels.
        /// </summary>
        public void ShowList(LLRect rootViewLocal, int windowHeight)
        {
            //HACK: shouldn't have to know about scale here
            List.FitContents(192, windowHeight - 50);

            LLRect rect = List.Rect;
            int minWidth = Rect.Width;
            int maxWidth = Math.Max(minWidth, MAX_COMBO_WIDTH);
            // make sure we have up to date content width metrics
            int listWidth = LLMath.Clamp(List.CalcMaxContentWidth(), minWidth, maxWidth);

            if (mListBelow)
            {
                if (rect.Height <= -rootViewLocal.Bottom)
                {
                    // Move rect so it hangs off the bottom of this view
                    rect.SetLeftTopAndSize(0, 0, listWidth, rect.Height);
                }
                else
                {
                    // stack on top or bottom, depending on which has more room
                    if (-rootViewLocal.Bottom > rootViewLocal.Top - Rect.Height)
                    {
                        // Move rect so it hangs off the bottom of this view
                        rect.SetLeftTopAndSize(0, 0, listWidth, Math.Min(-rootViewLocal.Bottom, rect.Height));
                    }
                    else
                    {
                        // move rect so it stacks on top of this view (clipped to size of screen)
                        rect.SetOriginAndSize(0, Rect.Height, listWidth, Math.Min(rootViewLocal.Top - Rect.Height, rect.Height));
                    }
                }
            }
            else // ABOVE
            {
                if (rect.Height <= rootViewLocal.Top - Rect.Height)
                {
                    // move rect so it stacks on top of this view (clipped to size of screen)
                    rect.SetOriginAndSize(0, Rect.Height, listWidth, Math.Min(rootViewLocal.Top - Rect.Height, rect.Height));
                }
                else
                {
                    // stack on top or bottom, depending on which has more room
                    if (-rootViewLocal.Bottom > rootViewLocal.Top - Rect.Height)
                    {
                        // Move rect so it hangs off the bottom of this view
                        rect.SetLeftTopAndSize(0, 0, listWidth, Math.Min(-rootViewLocal.Bottom, rect.Height));
                    }
                    else
                    {
                        // move rect so it stacks on top of this view (clipped to size of screen)
                        rect.SetOriginAndSize(0, Rect.Height, listWidth, Math.Min(rootViewLocal.Top - Rect.Height, rect.Height));
                    }
                }
            }
            List.SetOrigin(rect.Left, rect.Bottom);
            List.Reshape(rect.Width, rect.Height);
            TranslateIntoRect(List, rootViewLocal);

            // Make sure we didn't go off bottom of screen
            int y = List.Rect.Bottom - rootViewLocal.Bottom;
            if (y < 0)
            {
                List.Translate(0, -y);
            }

            // Show the list and push the button down
            Button.ToggleState = true;
            List.SetVisible(true);
        }

        /// <summary>LLComboBox::hideList.</summary>
        public void HideList()
        {
            if (List.Visible)
            {
                Button.ToggleState = false;
                List.SetVisible(false);
            }
        }

        /// <summary>LLView::translateIntoRect (getNeededTranslation with no overlap allowance).</summary>
        private static void TranslateIntoRect(LLView view, LLRect constraint)
        {
            LLRect input = view.Rect;
            int keepW = input.Width;
            int keepH = input.Height;
            int dx = 0, dy = 0;
            if (keepW <= constraint.Width && keepH <= constraint.Height)
            {
                if (input.Right - keepW < constraint.Left)
                {
                    dx = constraint.Left - (input.Right - keepW);
                }
                else if (input.Left + keepW > constraint.Right)
                {
                    dx = constraint.Right - (input.Left + keepW);
                }
                if (input.Top > constraint.Top)
                {
                    dy = constraint.Top - input.Top;
                }
                else if (input.Top - keepH < constraint.Bottom)
                {
                    dy = constraint.Bottom - (input.Top - keepH);
                }
            }
            view.Translate(dx, dy);
        }
    }

    /// <summary>
    /// LLFlyoutButton (llflyoutbutton.cpp): a combo box (never with text entry) with an action button on the left
    /// ("action_button", named and labelled by the flyout's label) and the drop-down arrow on the right.
    /// </summary>
    public sealed class LLFlyoutButton : LLComboBox
    {
        private const int FLYOUT_BUTTON_ARROW_WIDTH = 22;

        private bool mToggleState;

        public LLButton ActionButton { get; private set; }

        /// <summary>LLFlyoutButton::Params: allow_text_entry defaults to false and the XUI's is Deprecated.</summary>
        protected override bool AllowTextEntryParam => false;

        /// <summary>LLFlyoutButton::LLFlyoutButton: LLComboBox's, then the action button.</summary>
        protected internal override void Construct()
        {
            base.Construct();

            // Always use text box
            // Text label button
            var bp = new LLUIParams("button")
            {
                Name = LabelParam,
                Rect = LLRect.FromLeftBottom(0, 0, Rect.Width - FLYOUT_BUTTON_ARROW_WIDTH - 2 * BTN_DROP_SHADOW, Rect.Height),
                FollowsFlags = Follows.All,
            };
            bp.Set("label", LabelParam);
            if (Provided("font"))
            {
                bp.Set("font", Font);
            }
            bp.From(Node, "action_button.");
            ActionButton = LLUIFactory.Create<LLButton>(bp, Ui);
            AddChild(ActionButton);
        }

        /// <summary>LLFlyoutButton::postBuild: the drop-down button moves to the right edge.</summary>
        protected internal override void OnPostBuild()
        {
            base.OnPostBuild();
            LLRect rect = LocalRect;
            int arrowWidth = Math.Max(FLYOUT_BUTTON_ARROW_WIDTH, ArrowWidth);
            Button.SetRect(new LLRect(Rect.Width - Math.Max(8, arrowWidth) - 2 * BTN_DROP_SHADOW,
                                      rect.Top, rect.Right, rect.Bottom));
            Button.Follows = Follows.Bottom | Follows.Top | Follows.Right;
        }

        /// <summary>LLFlyoutButton::setToggleState.</summary>
        public void SetToggleState(bool state) => mToggleState = state;

        /// <summary>LLFlyoutButton::draw: both buttons show the toggle state; the drop-down button has no label.</summary>
        protected internal override void DrawLayout()
        {
            ActionButton.ToggleState = mToggleState;
            Button.ToggleState = mToggleState;
            //FIXME: this should be an attribute of comboboxes, whether they have a distinct label or
            // the label reflects the last selected item, for now we have to manually remove the label
            SetLabel("");
            base.DrawLayout();
        }
    }
}
