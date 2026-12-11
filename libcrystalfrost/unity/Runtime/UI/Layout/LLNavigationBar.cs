// libcrystalfrost - the navigation bar's widgets (panel_navigation_bar.xml), ported to C# from Firestorm's indra/newview:
// LLPullButton (llnavigationbar.cpp), LLLocationInputCtrl (lllocationinputctrl.cpp), LLSearchComboBox
// (llsearchcombobox.cpp) and LLFavoritesBarCtrl (llfavoritesbar.cpp): the children each makes in code, where it puts
// them, and the placement each does at run time (the location field's parcel icons, its maturity icon and text padding;
// the favorites bar's landmark buttons and chevron) with the renderer's text widths. Their logic stays the library's
// (port/cf_navbar_model.h); the renderer applies the library's state to these views, then runs the placement.
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLURLLineEditor (llurllineeditorctrl.cpp): the location field's line editor.</summary>
    public sealed class LLURLLineEditor : LLLineEditor
    {
    }

    /// <summary>
    /// LLPullButton (llnavigationbar.cpp): a button that also fires when the mouse leaves it, pressed, in its drag
    /// direction ("direction": down / up / left / right), or when held down (LLButton's held-down callback): the back /
    /// forward buttons' teleport history menu.
    /// </summary>
    public sealed class LLPullButton : LLButton
    {
        private float mDirX, mDirY;

        protected internal override void Construct()
        {
            base.Construct();
            SetDirectionFromName(PS("direction", "down"));
        }

        /// <summary>LLButton's held_down_delay (seconds): the held-down callback's first call.</summary>
        public float HeldDownDelay
        {
            get
            {
                string s = PS("held_down_delay.seconds", "0.5");
                return float.TryParse(s, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture,
                                      out float f) ? f : 0.5f;
            }
        }

        /// <summary>
        /// LLPullButton::onMouseLeave: the mouse left the button (at x, y in its coordinates) while pressed at
        /// (downX, downY): whether it was pulled (the angle between the drag direction and the mouse's is under 45
        /// degrees, 0.5 * F_PI_BY_TWO).
        /// </summary>
        public bool IsPull(float downX, float downY, float x, float y)
        {
            float cx = x - downX;
            float cy = y - downY;
            return AngleBetween(mDirX, mDirY, cx, cy) < 0.5f * (MathF.PI / 2f);
        }

        /// <summary>LLPullButton::setDirectionFromName (verbatim, "right" included).</summary>
        private void SetDirectionFromName(string name)
        {
            if (name == "left")
            {
                mDirX = -1f; mDirY = 0f;
            }
            else if (name == "right")
            {
                mDirX = 0f; mDirY = 1f;
            }
            else if (name == "down")
            {
                mDirX = 0f; mDirY = -1f;
            }
            else if (name == "up")
            {
                mDirX = 0f; mDirY = 1f;
            }
        }

        /// <summary>v2math.h angle_between.</summary>
        private static float AngleBetween(float ax, float ay, float bx, float by)
        {
            float al = MathF.Sqrt(ax * ax + ay * ay);
            float bl = MathF.Sqrt(bx * bx + by * by);
            if (al > 0f) { ax /= al; ay /= al; }
            if (bl > 0f) { bx /= bl; by /= bl; }
            float cosine = ax * bx + ay * by;
            return cosine >= 1f ? 0f : cosine <= -1f ? MathF.PI : MathF.Acos(cosine);
        }
    }

    /// <summary>LLLocationInputCtrl (lllocationinputctrl.cpp): the location field.</summary>
    public sealed class LLLocationInputCtrl : LLComboBox
    {
        private const int BTN_DROP_SHADOW = 2;

        // LLLocationInputCtrl::EParcelIcon order
        public static readonly string[] ParcelIconBlocks =
        {
            "voice_icon", "fly_icon", "push_icon", "build_icon", "scripts_icon", "damage_icon", "see_avatars_icon",
            "pathfinding_dirty_icon", "pathfinding_disabled_icon",
        };

        private int mIconHPad;
        private int mAddLandmarkHPad;

        public LLButton InfoButton { get; private set; }
        public LLButton AddLandmarkButton { get; private set; }
        public LLButton MaturityButton { get; private set; }
        public LLButton ForSaleButton { get; private set; }
        public LLTextBox DamageText { get; private set; }
        public readonly LLIconCtrl[] ParcelIcons = new LLIconCtrl[9];

        /// <summary>The text entry's paddings (LLLineEditor::setTextPadding: refreshParcelIcons sets the right one).</summary>
        public int TextPadLeft { get; private set; }
        public int TextPadRight { get; private set; }

        /// <summary>LLLocationInputCtrl::LLLocationInputCtrl.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            mIconHPad = P("icon_hpad", 0);
            mAddLandmarkHPad = P("add_landmark_hpad", 0);

            // Lets replace default LLLineEditor with LLLocationLineEditor
            // to make needed escaping while copying and cutting url
            RemoveChild(TextEntry);

            // Can't access old mTextEntry fields as they are protected, so lets build new params
            // That is C&P from LLComboBox::createLineEditor function
            int arrowWidth = ArrowWidth;
            var textEntryRect = new LLRect(0, Rect.Height, Rect.Width, 0);
            textEntryRect.Right -= Math.Max(8, arrowWidth) + 2 * BTN_DROP_SHADOW;

            var ep = new LLUIParams("line_editor")
            {
                Rect = textEntryRect,
                FollowsFlags = Follows.All,
            };
            ep.Set("default_text", "").Set("commit_on_focus_lost", false);
            ep.From(Node, "combo_editor.");
            var entry = LLUIFactory.Create<LLURLLineEditor>(ep, Ui);
            AddChild(entry);
            TextEntry = entry;
            TextPadLeft = entry.TextPadLeft;
            TextPadRight = entry.TextPadRight;

            // "Place information" button.
            InfoButton = Block<LLButton>("button", "info_button.");

            // "Add landmark" button.
            var al = new LLUIParams("button");
            if (Provided("add_landmark_image_selected"))
            {
                al.Set("image_selected", PS("add_landmark_image_selected"));
            }
            if (Provided("add_landmark_image_hover"))
            {
                al.Set("image_hover_unselected", PS("add_landmark_image_hover"));
            }
            al.From(Node, "add_landmark_button.");
            AddLandmarkButton = LLUIFactory.Create<LLButton>(al, Ui);
            EnableAddLandmarkButton(true);
            AddChild(AddLandmarkButton);

            MaturityButton = Block<LLButton>("button", "maturity_button.");
            ForSaleButton = Block<LLButton>("button", "for_sale_button.");

            // Parcel property icons, in LLLocationInputCtrl's creation order
            ParcelIcons[0] = Block<LLIconCtrl>("icon", "voice_icon.");
            ParcelIcons[1] = Block<LLIconCtrl>("icon", "fly_icon.");
            ParcelIcons[2] = Block<LLIconCtrl>("icon", "push_icon.");
            ParcelIcons[3] = Block<LLIconCtrl>("icon", "build_icon.");
            ParcelIcons[4] = Block<LLIconCtrl>("icon", "scripts_icon.");
            ParcelIcons[5] = Block<LLIconCtrl>("icon", "damage_icon.");
            ParcelIcons[7] = Block<LLIconCtrl>("icon", "pathfinding_dirty_icon.");
            ParcelIcons[8] = Block<LLIconCtrl>("icon", "pathfinding_disabled_icon.");
            DamageText = Block<LLTextBox>("text", "damage_text.");
            ParcelIcons[6] = Block<LLIconCtrl>("icon", "see_avatars_icon.");

            UpdateWidgetLayout();
        }

        private T Block<T>(string tag, string prefix) where T : LLView, new()
        {
            var p = new LLUIParams(tag);
            p.From(Node, prefix);
            T view = LLUIFactory.Create<T>(p, Ui);
            AddChild(view);
            return view;
        }

        /// <summary>LLLocationInputCtrl::enableAddLandmarkButton (the image only; the library's state replaces it).</summary>
        private void EnableAddLandmarkButton(bool val)
        {
            string img = val ? PS("add_landmark_image_enabled") : PS("add_landmark_image_disabled");
            if (!string.IsNullOrEmpty(img))
            {
                AddLandmarkButton.ImageUnselected = img;
            }
        }

        /// <summary>LLLocationInputCtrl::updateWidgetlayout.</summary>
        private void UpdateWidgetLayout()
        {
            LLRect rect = LocalRect;
            LLRect histBtnRect = Button.Rect;

            // Info button is set in the XUI XML location_input.xml

            // "Add Landmark" button
            LLRect alBtnRect = AddLandmarkButton.Rect;
            alBtnRect.Translate(histBtnRect.Left - mIconHPad - alBtnRect.Width, (rect.Height - alBtnRect.Height) / 2);
            AddLandmarkButton.SetRect(alBtnRect);
        }

        /// <summary>layout_widget (lllocationinputctrl.cpp): returns the new right edge.</summary>
        private static int LayoutWidget(LLView widget, int right)
        {
            if (widget.Visible)
            {
                LLRect rect = widget.Rect;
                rect.Left = right - rect.Width;
                rect.Right = right;
                widget.SetRect(rect);
                right -= rect.Width;
            }
            return right;
        }

        /// <summary>
        /// LLLocationInputCtrl::refreshParcelIcons' placement: the "for sale" button and the parcel icons the library
        /// shows, right to left from the "Add landmark" star, and the text entry's right padding.
        /// <paramref name="showProperties"/>: NavBarShowParcelProperties.
        /// </summary>
        public void RefreshParcelIcons(bool showProperties)
        {
            // Our "cursor" moving right to left
            int x = AddLandmarkButton.Rect.Left;

            x = LayoutWidget(ForSaleButton, x);

            if (showProperties)
            {
                // Padding goes to left of both landmark star and for sale btn
                x -= mAddLandmarkHPad;

                // Slide the parcel icons rect from right to left, adjusting rectangles
                for (int i = 0; i < ParcelIcons.Length; ++i)
                {
                    x = LayoutWidget(ParcelIcons[i], x);
                    x -= mIconHPad;
                }
                x = LayoutWidget(DamageText, x);
                x -= mIconHPad;
            }

            if (TextEntry != null)
            {
                TextPadRight = TextEntry.Rect.Right - x;
            }
        }

        /// <summary>
        /// LLLocationInputCtrl::positionMaturityButton: the maturity icon just after the text (its width in the
        /// editor's font plus a space's), hidden when the text area is too narrow. <paramref name="textWidth"/> and
        /// <paramref name="spaceWidth"/>: the renderer's widths of the editor's text and of " ".
        /// </summary>
        public void PositionMaturityButton(int textWidth, int spaceWidth)
        {
            // Calculate the right edge of rendered text + a whitespace.
            int leftPad = TextPadLeft + textWidth + spaceWidth;

            LLRect rect = MaturityButton.Rect;
            rect.SetOriginAndSize(leftPad, rect.Bottom, rect.Width, rect.Height);
            MaturityButton.SetRect(rect);

            // Hide icon if it text area is not width enough to display it, show otherwise.
            MaturityButton.SetVisible(rect.Right < TextEntry.Rect.Width - TextPadRight);
        }
    }

    /// <summary>LLSearchComboBox (llsearchcombobox.cpp): the search field.</summary>
    public sealed class LLSearchComboBox : LLComboBox
    {
        public LLButton SearchButton { get; private set; }

        /// <summary>LLSearchComboBox::LLSearchComboBox.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            int topPad = P("search_button.top_pad", 0);
            int height = P("search_button.height", 0);
            int width = P("search_button.width", 0);
            int leftPad = P("search_button.left_pad", 0);
            int btnTop = topPad + height;
            int btnRight = width + leftPad;
            var searchBtnRect = new LLRect(leftPad, btnTop, btnRight, topPad);

            var bp = new LLUIParams("button")
            {
                Name = "search_btn",
                Rect = searchBtnRect,
                FollowsFlags = Follows.Left | Follows.Top,
            };
            bp.Set("tab_stop", false);
            bp.From(Node, "search_button.");
            SearchButton = LLUIFactory.Create<LLButton>(bp, Ui);
            TextEntry.AddChild(SearchButton);

            SetButtonVisible(PB("dropdown_button_visible", false));
        }
    }

    /// <summary>LLFavoriteLandmarkButton (llfavoritesbar.cpp): a landmark's button on the favorites bar.</summary>
    public sealed class LLFavoriteLandmarkButton : LLButton
    {
        /// <summary>The landmark's inventory item id.</summary>
        public string LandmarkId;
    }

    /// <summary>
    /// LLFavoritesBarCtrl (llfavoritesbar.cpp): the chevron ("more_btn") and the label it makes, and
    /// updateButtons / createButton: the landmark buttons that fit, then the chevron for the rest.
    /// </summary>
    public sealed class LLFavoritesBarCtrl : LLUICtrl
    {
        /// <summary>A landmark of the favorites bar (the library's "favorites").</summary>
        public struct Favorite
        {
            public string Id;
            public string Name;
        }

        private readonly List<Favorite> mItems = new();
        private LLButton mLastTab;
        // collectFavoriteItems: false until the library has the favorites folder (its first "favorites")
        private bool mCollected;

        public LLUICtrl MoreCtrl { get; private set; }
        public LLTextBox BarLabel { get; private set; }

        /// <summary>mFirstDropDownItem: the first landmark of the overflow menu (the chevron's).</summary>
        public int FirstDropDownItem { get; private set; }

        public IReadOnlyList<Favorite> Items => mItems;

        /// <summary>mFont.</summary>
        public string BarFont => PS("font", "SansSerifSmall");

        /// <summary>LLFavoritesBarCtrl::LLFavoritesBarCtrl.</summary>
        protected internal override void Construct()
        {
            //make chevron button
            // <FS:Ansariel> Allow V3 and FS style favorites bar
            bool chevron = false;
            foreach (string key in Node.Attrs.Keys)
            {
                chevron = chevron || key.StartsWith("chevron_button.", StringComparison.Ordinal);
            }
            if (chevron)
            {
                var cp = new LLUIParams("button");
                cp.From(Node, "chevron_button.");
                MoreCtrl = LLUIFactory.Create<LLButton>(cp, Ui);
                AddChild(MoreCtrl);
            }
            else
            {
                var mp = new LLUIParams("text");
                mp.From(Node, "more_button.");
                MoreCtrl = LLUIFactory.Create<LLTextBox>(mp, Ui);
                AddChild(MoreCtrl);
                LLRect rect = MoreCtrl.Rect;
                MoreCtrl.SetRect(new LLRect(rect.Left - rect.Width, rect.Top, rect.Right, rect.Bottom));
            }
            // </FS:Ansariel>

            var lp = new LLUIParams("text");
            // the <label> element's text (the generator gives it as the bar's "label")
            if (Provided("label"))
            {
                lp.Set("value", PS("label"));
            }
            lp.From(Node, "label.");
            BarLabel = LLUIFactory.Create<LLTextBox>(lp, Ui);
            AddChild(BarLabel);
        }

        /// <summary>LLFavoritesBarCtrl::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            int deltaWidth = width - Rect.Width;
            int deltaHeight = height - Rect.Height;
            bool forceUpdate = deltaWidth != 0 || deltaHeight != 0;
            base.Reshape(width, height, calledFromParent);
            if (BarLabel != null)
            {
                UpdateButtons(forceUpdate);
            }
        }

        /// <summary>The library's landmarks changed (LLFavoritesBarCtrl::changed -> updateButtons).</summary>
        public void SetItems(IReadOnlyList<Favorite> items)
        {
            bool same = items.Count == mItems.Count;
            for (int i = 0; same && i < items.Count; i++)
            {
                same = items[i].Id == mItems[i].Id && items[i].Name == mItems[i].Name;
            }
            mItems.Clear();
            mItems.AddRange(items);
            if (!same || !mCollected)
            {
                mCollected = true;
                UpdateButtons(false);
            }
        }

        /// <summary>LLFavoritesBarCtrl::getButtonParams (favorites_bar_button.xml).</summary>
        private static XuiNode ButtonParams => XuiFiles.Get("favorites_bar_button.xml");

        /// <summary>LLFavoritesBarCtrl::updateButtons.</summary>
        public void UpdateButtons(bool forceUpdate)
        {
            XuiNode buttonParams = ButtonParams;
            if (!mCollected || buttonParams == null)
            {
                return;
            }

            if (mItems.Count == 0)
            {
                BarLabel.SetVisible(true);
                mLastTab = null;
            }
            else
            {
                BarLabel.SetVisible(false);
            }

            // llui's child list runs front (newest) to back: the reverse of Children
            var childs = new List<LLView>(Children);
            childs.Reverse();
            int childIt = 0;
            int firstChangedItemIndex = 0;
            if (!forceUpdate)
            {
                //lets find first changed button
                while (childIt < childs.Count && firstChangedItemIndex < mItems.Count)
                {
                    if (childs[childIt] is LLFavoriteLandmarkButton button)
                    {
                        Favorite item = mItems[firstChangedItemIndex];
                        // an child's order  and mItems  should be same
                        if (button.LandmarkId != item.Id // sort order has been changed
                            || button.LabelSelected != item.Name) // favorite's name has been changed
                        {
                            break;
                        }
                        firstChangedItemIndex++;
                    }
                    childIt++;
                }
            }
            // now first_changed_item_index should contains a number of button that need to change

            if (firstChangedItemIndex <= mItems.Count)
            {
                // Rebuild the buttons only
                for (int i = childIt; i < childs.Count; i++)
                {
                    //lets remove other landmarks button and rebuild it
                    if (childs[i] is LLFavoriteLandmarkButton button)
                    {
                        if (mLastTab == button)
                        {
                            mLastTab = null;
                        }
                        RemoveChild(button);
                    }
                }
                // we have to remove ChevronButton to make sure that the last item will be LandmarkButton to get the right aligning
                // keep in mind that we are cutting all buttons in space between the last visible child of favbar and ChevronButton
                if (MoreCtrl.Parent == this)
                {
                    RemoveChild(MoreCtrl);
                }
                int lastRightEdge = 0;
                //calculate new buttons offset
                if (Children.Count > 0)
                {
                    //find last visible child to get the rightest button offset (llui's back of the list: Children's first)
                    foreach (LLView child in Children)
                    {
                        if (child.Visible)
                        {
                            lastRightEdge = child.Rect.Right;
                            break;
                        }
                    }
                }
                //last_right_edge is saving coordinates
                int j = firstChangedItemIndex;
                for (; j < mItems.Count; j++)
                {
                    LLButton lastNewButton = CreateButton(mItems[j], buttonParams, lastRightEdge);
                    if (lastNewButton == null)
                    {
                        break;
                    }
                    SendChildToBack(lastNewButton);
                    lastRightEdge = lastNewButton.Rect.Right;

                    mLastTab = lastNewButton;
                }
                if (mLastTab == null && mItems.Count > 0)
                {
                    // mMoreTextBox was removed, so LLFavoriteLandmarkButtons
                    // should be the only ones in the list
                    mLastTab = Children.Count > 0 ? Children[0] as LLFavoriteLandmarkButton : null;
                }

                FirstDropDownItem = j;
                // Chevron button
                if (FirstDropDownItem < mItems.Count)
                {
                    int buttonHGap = buttonParams.Left; // default value
                    // Chevron button should stay right aligned
                    LLRect rect = MoreCtrl.Rect;
                    rect.Translate(Rect.Right - rect.Right - buttonHGap, 0);

                    AddChild(MoreCtrl);
                    MoreCtrl.SetRect(rect);
                    MoreCtrl.SetVisible(true);
                }
            }
            Touch();
        }

        /// <summary>LLFavoritesBarCtrl::createButton.</summary>
        private LLButton CreateButton(Favorite item, XuiNode buttonParams, int xOffset)
        {
            int defButtonWidth = buttonParams.Width;
            int buttonXDelta = buttonParams.Left; // default value
            int currX = xOffset;

            /**
             * WORKAROUND:
             * There are some problem with displaying of fonts in buttons.
             * Empty space or ellipsis might be displayed instead of last symbols, even though the width of the button is enough.
             * The problem disappears if we pad the button with 20 pixels.
             */
            int requiredWidth = UiOrDefault.TextWidth(item.Name, BarFont) + 20;
            int width = requiredWidth > defButtonWidth ? defButtonWidth : requiredWidth;

            // do we have a place for next button + double buttonHGap + mMoreTextBox ?
            if (currX + width + 2 * buttonXDelta + MoreCtrl.Rect.Width > Rect.Right)
            {
                return null;
            }
            var p = new LLUIParams("button");
            p.FromAll(buttonParams);
            var favBtn = LLUIFactory.Create<LLFavoriteLandmarkButton>(p, Ui);
            AddChild(favBtn);

            LLRect buttRect = favBtn.Rect;
            favBtn.LandmarkId = item.Id;
            buttRect.SetOriginAndSize(currX + buttonXDelta, favBtn.Rect.Bottom, width, favBtn.Rect.Height);

            favBtn.SetRect(buttRect);
            // change only left and save bottom
            favBtn.SetLabel(item.Name);
            return favBtn;
        }
    }
}
