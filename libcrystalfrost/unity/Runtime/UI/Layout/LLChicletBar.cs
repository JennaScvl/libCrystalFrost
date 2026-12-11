// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of newview's llchicletbar.cpp (LLChicletBar's reshape) and llchiclet.cpp (LLChicletPanel's
// add / remove / arrange / trim / scroll, the chiclets' own layout from their widget templates, the wells' buttons).
// What the chiclets are and do (the IM sessions, the script and offer notifications, the wells' counts, the clicks
// and menus) is the library's: the chiclet model (port/cf_chiclet_model.h) publishes it, the renderer replays the
// panel's operations here (LLChicletPanel.SyncChiclets) and draws the views.

using System;
using System.Collections.Generic;
using System.Globalization;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>llui's parameter rectangles for widgets created in code from a parameter block (no XUI layout).</summary>
    public static class XuiParamRect
    {
        private static bool TryInt(IReadOnlyDictionary<string, string> attrs, string key, out int value)
        {
            value = 0;
            if (attrs.TryGetValue(key, out string v)
                && float.TryParse(v, NumberStyles.Float, CultureInfo.InvariantCulture, out float f))
            {
                value = (int)f;
                return true;
            }
            return false;
        }

        /// <summary>ParamValue&lt;LLRect&gt;::updateValueFromBlock: left / right / width, bottom / top / height (keys
        /// under <paramref name="prefix"/>, e.g. "avatar_icon.").</summary>
        public static LLRect FromParams(IReadOnlyDictionary<string, string> attrs, string prefix = "")
        {
            bool hasLeft = TryInt(attrs, prefix + "left", out int left);
            bool hasRight = TryInt(attrs, prefix + "right", out int right);
            bool hasWidth = TryInt(attrs, prefix + "width", out int width);
            bool hasBottom = TryInt(attrs, prefix + "bottom", out int bottom);
            bool hasTop = TryInt(attrs, prefix + "top", out int top);
            bool hasHeight = TryInt(attrs, prefix + "height", out int height);

            var rect = new LLRect();
            // prefer explicit left and right
            if (hasLeft && hasRight)
            {
                rect.Left = left;
                rect.Right = right;
            }
            // otherwise use width along with specified side, if any
            else if (hasWidth)
            {
                if (hasRight)
                {
                    rect.Right = right;
                    rect.Left = right - width;
                }
                else
                {
                    rect.Left = left;
                    rect.Right = left + width;
                }
            }
            else
            {
                rect.Left = left;
                rect.Right = right;
            }

            // prefer explicit bottom and top
            if (hasBottom && hasTop)
            {
                rect.Bottom = bottom;
                rect.Top = top;
            }
            else if (hasHeight)
            {
                if (hasTop)
                {
                    rect.Top = top;
                    rect.Bottom = top - height;
                }
                else
                {
                    rect.Bottom = bottom;
                    rect.Top = bottom + height;
                }
            }
            else
            {
                rect.Bottom = bottom;
                rect.Top = top;
            }
            return rect;
        }

        /// <summary>LLView's "follows" string ("left|top|bottom", "all") as flags.</summary>
        public static Follows ParseFollows(string follows, Follows fallback)
        {
            if (string.IsNullOrEmpty(follows))
            {
                return fallback;
            }
            Follows f = Follows.None;
            foreach (string part in follows.Split('|'))
            {
                switch (part.Trim())
                {
                    case "left": f |= Follows.Left; break;
                    case "right": f |= Follows.Right; break;
                    case "top": f |= Follows.Top; break;
                    case "bottom": f |= Follows.Bottom; break;
                    case "all": f |= Follows.All; break;
                }
            }
            return f;
        }

        /// <summary>
        /// A widget made in code from a parameter block of a template (LLUICtrlFactory::create&lt;T&gt;(p.block)): the
        /// block's parameters over the widget's own template (ParamDefaults), its rectangle from the parameters.
        /// </summary>
        public static LLView CreatePart(XuiNode owner, string block, string widgetTag)
        {
            string prefix = block + ".";
            var pairs = new List<string>();
            var own = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (KeyValuePair<string, string> kv in owner.Attrs)
            {
                if (kv.Key.StartsWith(prefix, StringComparison.Ordinal))
                {
                    own[kv.Key.Substring(prefix.Length)] = kv.Value;
                }
            }
            XuiNode template = XuiFiles.Template(widgetTag);
            if (template != null)
            {
                foreach (KeyValuePair<string, string> kv in template.Attrs)
                {
                    if (!own.ContainsKey(kv.Key))
                    {
                        pairs.Add(kv.Key);
                        pairs.Add(kv.Value);
                    }
                }
            }
            foreach (KeyValuePair<string, string> kv in own)
            {
                pairs.Add(kv.Key);
                pairs.Add(kv.Value);
            }
            LLRect rect = FromParams(own);
            Follows follows = ParseFollows(own.TryGetValue("follows", out string f) ? f : null, Follows.Left | Follows.Top);
            string name = own.TryGetValue("name", out string n) ? n : block;
            var node = new XuiNode(widgetTag, name, rect.Left, rect.Bottom, rect.Width, rect.Height, (int)follows,
                                   pairs.ToArray(), null, null);
            var view = new LLView { Name = name, Tag = widgetTag, Node = node, Follows = follows };
            view.SetRect(rect);
            view.SetVisible(node.GetBool("visible", true));
            return view;
        }
    }

    /// <summary>
    /// A chiclet (LLChiclet / LLIMChiclet and its kinds: fs_chiclet_im_p2p, fs_chiclet_im_group, fs_chiclet_im_adhoc,
    /// chiclet_script, chiclet_offer): its parts as its constructor creates them from its widget template, and the
    /// width it asks for (setRequiredWidth) as its counter and voice indicator show.
    /// </summary>
    public sealed class LLChiclet : LLView
    {
        public string SessionId { get; private set; } = "";
        /// <summary>The widget template ("fs_chiclet_im_p2p", ...).</summary>
        public string ChicletType { get; private set; }

        /// <summary>mDefaultWidth: the template's width, without counter or voice indicator.</summary>
        public int DefaultWidth { get; private set; }
        public bool CounterEnabled { get; private set; }
        public bool ShowCounter { get; private set; }
        public bool ShowSpeaker { get; private set; }

        public LLView ChicletButton { get; private set; }
        public LLView NewMessagesIcon { get; private set; }
        public LLView Icon { get; private set; }
        public LLView CounterCtrl { get; private set; }
        public LLView SpeakerCtrl { get; private set; }

        /// <summary>The chiclet's size changed (LLChicletPanel::onChicletSizeChanged arranges).</summary>
        public event Action<LLChiclet> SizeChanged;

        public static bool IsImType(string type)
            => type == "fs_chiclet_im_p2p" || type == "fs_chiclet_im_group" || type == "fs_chiclet_im_adhoc";

        /// <summary>LLUICtrlFactory::create&lt;T&gt;(T::Params()): the chiclet as its constructor builds it; null for an
        /// unknown type.</summary>
        public static LLChiclet Create(string type)
        {
            XuiNode t = XuiFiles.Template(type);
            if (t == null)
            {
                return null;
            }
            var c = new LLChiclet
            {
                Name = t.Get("name", type),
                Tag = type,
                Node = t,
                ChicletType = type,
                Follows = XuiParamRect.ParseFollows(t.Get("follows"), Follows.Left | Follows.Top),
            };
            LLRect rect = XuiParamRect.FromParams(t.Attrs);
            c.SetRect(rect);

            // LLChiclet: mShowCounter(p.show_counter); LLIMChiclet: mDefaultWidth(p.rect().getWidth()),
            // enableCounterControl(p.enable_counter)
            c.ShowCounter = t.GetBool("show_counter", true);
            c.DefaultWidth = rect.Width;
            c.CounterEnabled = t.GetBool("enable_counter", false);
            if (!c.CounterEnabled)
            {
                c.ShowCounter = false;
            }

            if (IsImType(type))
            {
                // LLIMP2PChiclet / LLAdHocChiclet / LLIMGroupChiclet::LLIMP2PChiclet
                c.ChicletButton = c.AddPart("chiclet_button", "button");
                c.NewMessagesIcon = c.AddPart("new_message_icon", "icon");
                c.Icon = c.AddPart(type == "fs_chiclet_im_group" ? "group_icon" : "avatar_icon", "icon");
                c.CounterCtrl = c.AddPart("unread_notifications", "text");
                // setCounter(getCounter()), setShowCounter(getShowCounter()): no change
                c.SpeakerCtrl = c.AddPart("speaker", "output_monitor");
                c.SendChildToFront(c.NewMessagesIcon);
                c.SetShowSpeaker(t.GetBool("show_speaker", false));
            }
            else
            {
                // LLScriptChiclet / LLInvOfferChiclet
                c.ChicletButton = c.AddPart("chiclet_button", "button");
                c.NewMessagesIcon = c.AddPart("new_message_icon", "icon");
                c.Icon = c.AddPart("icon", "icon");
                c.SendChildToFront(c.NewMessagesIcon);
            }
            return c;
        }

        private LLView AddPart(string block, string widgetTag)
        {
            LLView part = XuiParamRect.CreatePart(Node, block, widgetTag);
            AddChild(part);
            return part;
        }

        /// <summary>setSessionId: the script / offer chiclets show their new message icon for a new notification.</summary>
        public void SetSessionId(string sessionId)
        {
            sessionId ??= "";
            if (!IsImType(ChicletType))
            {
                // LLScriptChiclet / LLInvOfferChiclet::setSessionId
                SetShowNewMessagesIcon(SessionId != sessionId);
            }
            SessionId = sessionId;
        }

        /// <summary>LLIMChiclet::setRequiredWidth.</summary>
        public void SetRequiredWidth()
        {
            int requiredWidth = DefaultWidth;
            if (ShowCounter && CounterCtrl != null)
            {
                requiredWidth += CounterCtrl.Rect.Width;
            }
            if (ShowSpeaker && SpeakerCtrl != null)
            {
                requiredWidth += SpeakerCtrl.Rect.Width;
            }
            Reshape(requiredWidth, Rect.Height);
            SizeChanged?.Invoke(this);
        }

        /// <summary>LLIMChiclet::setShowNewMessagesIcon.</summary>
        public void SetShowNewMessagesIcon(bool show)
        {
            NewMessagesIcon?.SetVisible(show);
            SetRequiredWidth();
        }

        /// <summary>LLIMChiclet::setShowSpeaker.</summary>
        public void SetShowSpeaker(bool show)
        {
            if (SpeakerCtrl == null)
            {
                return;     // script / offer chiclets have no voice indicator (llui never asks them)
            }
            ShowSpeaker = show;
            ToggleSpeakerControl();
        }

        /// <summary>LLIMChiclet::toggleSpeakerControl.</summary>
        private void ToggleSpeakerControl()
        {
            if (ShowSpeaker)
            {
                // move speaker to the right of chiclet icon
                LLRect speakerRc = SpeakerCtrl.Rect;
                speakerRc.SetLeftTopAndSize(DefaultWidth, speakerRc.Top, speakerRc.Width, speakerRc.Height);
                SpeakerCtrl.SetRect(speakerRc);

                if (ShowCounter && CounterCtrl != null)
                {
                    // move speaker to the right of counter
                    SpeakerCtrl.Translate(CounterCtrl.Rect.Width, 0);
                }
            }
            SetRequiredWidth();
            SpeakerCtrl.SetVisible(ShowSpeaker);
        }

        /// <summary>LLIMChiclet::setShowCounter.</summary>
        public void SetShowCounter(bool show)
        {
            if (!CounterEnabled)
            {
                return;
            }
            if (ShowCounter != show)
            {
                ShowCounter = show;
                // toggleCounterControl
                SetRequiredWidth();
                CounterCtrl?.SetVisible(ShowCounter);
            }
        }
    }

    /// <summary>What the library says a chiclet is (the chiclet model's "chiclets" entries the geometry depends on).</summary>
    public sealed class ChicletInfo
    {
        public string SessionId;
        public string Type;
        public bool ShowSpeaker;
        public bool ShowCounter;
        public bool NewMessages;
        /// <summary>LLChicletPanel::createChiclet scrolled to it when it was added (no IM floater docked).</summary>
        public bool ScrolledOnAdd = true;
    }

    /// <summary>LLChicletPanel: the chiclets in their scroll area, the scroll buttons, scrolling.</summary>
    public sealed class LLChicletPanel : LLView
    {
        public int ChicletPadding;
        public int ScrollingOffset;
        public int ScrollButtonHPad;
        public int ScrollRatio;
        public int MinWidth;

        public readonly List<LLChiclet> Chiclets = new();
        public LLView ScrollArea { get; private set; }
        public LLView LeftScrollButton { get; private set; }
        public LLView RightScrollButton { get; private set; }
        public bool LeftScrollEnabled { get; private set; }
        public bool RightScrollEnabled { get; private set; }

        private bool mShowControls = true;

        /// <summary>LLChicletPanel::LLChicletPanel: its parameters and the scroll area (a panel following left and right,
        /// before the XUI children).</summary>
        public void InitFromXui(XuiNode node)
        {
            ChicletPadding = node.GetInt("chiclet_padding");
            ScrollingOffset = node.GetInt("scrolling_offset");
            ScrollButtonHPad = node.GetInt("scroll_button_hpad");
            ScrollRatio = node.GetInt("scroll_ratio");
            MinWidth = node.GetInt("min_width");
            ScrollArea = new LLView { Name = "panel", Tag = "chiclet_scroll_area", Follows = Follows.Left | Follows.Right };
            AddChild(ScrollArea);
        }

        /// <summary>LLChicletPanel::postBuild: the scroll buttons, disabled.</summary>
        protected internal override void OnPostBuild() => PostBuild();

        public void PostBuild()
        {
            LeftScrollButton = FindChild("chicklet_left_scroll_button", false);
            LeftScrollEnabled = false;
            RightScrollButton = FindChild("chicklet_right_scroll_button", false);
            RightScrollEnabled = false;
        }

        public int GetMinWidth() => MinWidth;

        public LLChiclet GetChiclet(int index) => index >= 0 && index < Chiclets.Count ? Chiclets[index] : null;

        public LLChiclet FindChiclet(string sessionId)
        {
            if (string.IsNullOrEmpty(sessionId))
            {
                return null;
            }
            foreach (LLChiclet c in Chiclets)
            {
                if (c.SessionId == sessionId)
                {
                    return c;
                }
            }
            return null;
        }

        public int GetChicletIndex(LLChiclet chiclet) => Chiclets.IndexOf(chiclet);

        /// <summary>LLChicletPanel::createChiclet&lt;T&gt;(session_id, index).</summary>
        public LLChiclet CreateChiclet(string type, string sessionId, int index, bool scrollTo)
        {
            LLChiclet chiclet = LLChiclet.Create(type);
            if (chiclet == null)
            {
                return null;
            }
            AddChiclet(chiclet, index);
            if (scrollTo)
            {
                ScrollToChiclet(chiclet);
            }
            chiclet.SetSessionId(sessionId);
            return chiclet;
        }

        /// <summary>LLChicletPanel::addChiclet.</summary>
        private void AddChiclet(LLChiclet chiclet, int index)
        {
            ScrollArea.AddChild(chiclet);

            // chiclets should be aligned to right edge of scroll panel
            int leftShift = 0;
            if (!CanScrollLeft())
            {
                // init left shift for the first chiclet in the list...
                if (Chiclets.Count == 0)
                {
                    // ...start from the right border of the scroll area for the first added chiclet
                    leftShift = ScrollArea.Rect.Width;
                }
                else
                {
                    // ... start from the left border of the first chiclet minus padding
                    leftShift = GetChiclet(0).Rect.Left - ChicletPadding;
                }

                // take into account width of the being added chiclet
                leftShift -= chiclet.GetRequiredRect().Width;

                // if we overflow the scroll area we do not need to shift chiclets
                if (leftShift < 0)
                {
                    leftShift = 0;
                }
            }

            Chiclets.Insert(Math.Min(Math.Max(index, 0), Chiclets.Count), chiclet);

            // shift first chiclet to place it in correct position.
            // rest ones will be placed in arrange()
            if (!CanScrollLeft())
            {
                GetChiclet(0).Translate(leftShift - GetChiclet(0).Rect.Left, 0);
            }

            chiclet.SizeChanged += _ => Arrange();
            Arrange();
        }

        /// <summary>LLChicletPanel::removeChiclet(index).</summary>
        public void RemoveChiclet(int index)
        {
            if (index < 0 || index >= Chiclets.Count)
            {
                return;
            }
            LLChiclet chiclet = Chiclets[index];
            ScrollArea.RemoveChild(chiclet);
            Chiclets.RemoveAt(index);
            Arrange();
        }

        /// <summary>LLChicletPanel::setChicletIndex ([SL:KB] UI-TabRearrange).</summary>
        public void SetChicletIndex(LLChiclet chiclet, int index)
        {
            if (index >= Chiclets.Count || index < 0)
            {
                return;
            }
            int curIndex = GetChicletIndex(chiclet);
            if (curIndex == -1)
            {
                return;
            }
            Chiclets.RemoveAt(curIndex);
            Chiclets.Insert(index, chiclet);
            Arrange();
        }

        /// <summary>LLChicletPanel::scrollToChiclet.</summary>
        public void ScrollToChiclet(LLChiclet chiclet)
        {
            LLRect rect = chiclet.Rect;
            if (rect.Left < 0)
            {
                Scroll(Math.Abs(rect.Left));
                ShowScrollButtonsIfNeeded();
            }
            else
            {
                int scrollWidth = ScrollArea.Rect.Width;
                if (rect.Right > scrollWidth)
                {
                    Scroll(-Math.Abs(rect.Right - scrollWidth));
                    ShowScrollButtonsIfNeeded();
                }
            }
        }

        /// <summary>LLChicletPanel::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            base.Reshape(width, height, calledFromParent);

            //Needed once- to avoid error at first call of reshape() before postBuild()
            if (LeftScrollButton == null || RightScrollButton == null)
            {
                return;
            }

            LLRect scrollButtonRect = LeftScrollButton.Rect;
            LeftScrollButton.SetRect(new LLRect(0, scrollButtonRect.Top, scrollButtonRect.Width, scrollButtonRect.Bottom));
            scrollButtonRect = RightScrollButton.Rect;
            RightScrollButton.SetRect(new LLRect(width - scrollButtonRect.Width, scrollButtonRect.Top, width, scrollButtonRect.Bottom));

            bool needShowScroll = NeedShowScroll();
            if (needShowScroll)
            {
                ScrollArea.SetRect(new LLRect(scrollButtonRect.Width + ScrollButtonHPad, height,
                                              width - scrollButtonRect.Width - ScrollButtonHPad, 0));
            }
            else
            {
                ScrollArea.SetRect(new LLRect(0, height, width, 0));
            }

            mShowControls = width >= MinWidth;
            ScrollArea.SetVisible(mShowControls);

            TrimChiclets();
            ShowScrollButtonsIfNeeded();
        }

        /// <summary>LLChicletPanel::arrange.</summary>
        public void Arrange()
        {
            if (Chiclets.Count == 0)
            {
                return;
            }

            //initial arrange of chicklets positions
            int chicletLeft = GetChiclet(0).Rect.Left;
            int size = Chiclets.Count;
            for (int n = 0; n < size; ++n)
            {
                LLChiclet chiclet = GetChiclet(n);
                int chicletWidth = chiclet.GetRequiredRect().Width;
                LLRect r = chiclet.Rect;
                chiclet.SetRect(new LLRect(chicletLeft, r.Top, chicletLeft + chicletWidth, r.Bottom));
                chicletLeft += chicletWidth + ChicletPadding;
            }

            //reset size and pos on mScrollArea
            LLRect rect = Rect;
            LLRect scrollButtonRect = LeftScrollButton.Rect;

            bool needShowScroll = NeedShowScroll();
            if (needShowScroll)
            {
                ScrollArea.SetRect(new LLRect(scrollButtonRect.Width + ScrollButtonHPad, rect.Height,
                                              rect.Width - scrollButtonRect.Width - ScrollButtonHPad, 0));
            }
            else
            {
                ScrollArea.SetRect(new LLRect(0, rect.Height, rect.Width, 0));
            }

            TrimChiclets();
            ShowScrollButtonsIfNeeded();
        }

        /// <summary>LLChicletPanel::trimChiclets.</summary>
        private void TrimChiclets()
        {
            // trim right
            if (Chiclets.Count > 0)
            {
                int lastChicletRight = Chiclets[Chiclets.Count - 1].Rect.Right;
                int firstChicletLeft = GetChiclet(0).Rect.Left;
                int scrollWidth = ScrollArea.Rect.Width;
                if (lastChicletRight < scrollWidth || firstChicletLeft > 0)
                {
                    ShiftChiclets(scrollWidth - lastChicletRight);
                }
            }
        }

        /// <summary>LLChicletPanel::needShowScroll.</summary>
        private bool NeedShowScroll()
        {
            if (Chiclets.Count == 0)
            {
                return false;
            }
            int chickletWidth = Chiclets[Chiclets.Count - 1].Rect.Right - Chiclets[0].Rect.Left;
            return chickletWidth > Rect.Width;
        }

        /// <summary>LLChicletPanel::showScrollButtonsIfNeeded.</summary>
        private void ShowScrollButtonsIfNeeded()
        {
            bool canScrollLeft = CanScrollLeft();
            bool canScrollRight = CanScrollRight();

            LeftScrollEnabled = canScrollLeft;
            RightScrollEnabled = canScrollRight;

            bool showScrollButtons = (canScrollLeft || canScrollRight) && mShowControls;

            LeftScrollButton.SetVisible(showScrollButtons);
            RightScrollButton.SetVisible(showScrollButtons);
        }

        /// <summary>LLChicletPanel::canScrollRight.</summary>
        public bool CanScrollRight()
        {
            if (Chiclets.Count == 0)
            {
                return false;
            }
            int scrollWidth = ScrollArea.Rect.Width;
            int lastChicletRight = Chiclets[Chiclets.Count - 1].Rect.Right;
            return lastChicletRight > scrollWidth;
        }

        /// <summary>LLChicletPanel::canScrollLeft.</summary>
        public bool CanScrollLeft()
        {
            if (Chiclets.Count == 0)
            {
                return false;
            }
            return GetChiclet(0).Rect.Left < 0;
        }

        private void Scroll(int offset) => ShiftChiclets(offset);

        /// <summary>LLChicletPanel::shiftChiclets.</summary>
        private void ShiftChiclets(int offset, int startIndex = 0)
        {
            if (startIndex < 0 || startIndex >= Chiclets.Count)
            {
                return;
            }
            for (int i = startIndex; i < Chiclets.Count; i++)
            {
                Chiclets[i].Translate(offset, 0);
            }
        }

        /// <summary>LLChicletPanel::scrollLeft.</summary>
        public void ScrollLeft()
        {
            if (CanScrollLeft())
            {
                int offset = ScrollingOffset;
                LLRect firstChicletRect = GetChiclet(0).Rect;

                // shift chiclets in case first chiclet is partially visible
                if (firstChicletRect.Left < 0 && firstChicletRect.Right > 0)
                {
                    offset = Math.Abs(firstChicletRect.Left);
                }

                Scroll(offset);
                ShowScrollButtonsIfNeeded();
            }
        }

        /// <summary>LLChicletPanel::scrollRight.</summary>
        public void ScrollRight()
        {
            if (CanScrollRight())
            {
                int offset = -ScrollingOffset;

                int lastChicletRight = Chiclets[Chiclets.Count - 1].Rect.Right;
                int scrollRectWidth = ScrollArea.Rect.Width;
                // if after scrolling, the last chiclet will not be aligned to
                // scroll area right side - align it.
                if (lastChicletRight + offset < scrollRectWidth)
                {
                    offset = scrollRectWidth - lastChicletRight;
                }

                Scroll(offset);
                ShowScrollButtonsIfNeeded();
            }
        }

        /// <summary>The left scroll button's mouse down (onLeftScrollClick).</summary>
        public void OnLeftScrollClick() => ScrollLeft();

        /// <summary>The right scroll button's mouse down (onRightScrollClick).</summary>
        public void OnRightScrollClick() => ScrollRight();

        /// <summary>LLChicletPanel::onLeftScrollHeldDown.</summary>
        public void OnLeftScrollHeldDown()
        {
            int offset = ScrollingOffset;
            ScrollingOffset = ScrollingOffset / ScrollRatio;
            ScrollLeft();
            ScrollingOffset = offset;
        }

        /// <summary>LLChicletPanel::onRightScrollHeldDown.</summary>
        public void OnRightScrollHeldDown()
        {
            int offset = ScrollingOffset;
            ScrollingOffset = ScrollingOffset / ScrollRatio;
            ScrollRight();
            ScrollingOffset = offset;
        }

        /// <summary>LLChicletPanel::handleScrollWheel.</summary>
        public void HandleScrollWheel(int clicks)
        {
            if (clicks > 0)
            {
                ScrollRight();
            }
            else
            {
                ScrollLeft();
            }
        }

        /// <summary>
        /// Replays the library's chiclet list onto this panel as llui changed it: chiclets that went are removed
        /// (removeChiclet), the remaining ones re-indexed (setChicletIndex), new ones created at their index
        /// (createChiclet: addChiclet, scrollToChiclet, setSessionId), then each chiclet's shown parts (the voice
        /// indicator, the counter, the new message icon) as their setters change them.
        /// </summary>
        public void SyncChiclets(IReadOnlyList<ChicletInfo> desired)
        {
            var wanted = new HashSet<string>(StringComparer.Ordinal);
            foreach (ChicletInfo info in desired)
            {
                if (!string.IsNullOrEmpty(info.SessionId))
                {
                    wanted.Add(info.SessionId);
                }
            }
            // LLChicletBar::sessionIDUpdated: an outgoing ad-hoc / group session got its id; the chiclet stays where it
            // is (setSessionId)
            for (int i = 0; i < Chiclets.Count && i < desired.Count; i++)
            {
                LLChiclet c = Chiclets[i];
                ChicletInfo info = desired[i];
                if ((c.ChicletType == "fs_chiclet_im_adhoc" || c.ChicletType == "fs_chiclet_im_group")
                    && !wanted.Contains(c.SessionId) && !string.IsNullOrEmpty(info.SessionId)
                    && FindChiclet(info.SessionId) == null && info.Type == c.ChicletType)
                {
                    c.SetSessionId(info.SessionId);
                }
            }

            for (int i = Chiclets.Count - 1; i >= 0; i--)
            {
                LLChiclet c = Chiclets[i];
                if (!wanted.Contains(c.SessionId) || !TypeMatches(c, desired))
                {
                    RemoveChiclet(i);
                }
            }

            // the survivors in the library's order
            int target = 0;
            foreach (ChicletInfo info in desired)
            {
                LLChiclet c = FindChiclet(info.SessionId);
                if (c == null)
                {
                    continue;
                }
                if (GetChicletIndex(c) != target)
                {
                    SetChicletIndex(c, target);
                }
                target++;
            }

            // the new ones at their indexes
            for (int i = 0; i < desired.Count; i++)
            {
                ChicletInfo info = desired[i];
                if (string.IsNullOrEmpty(info.SessionId) || FindChiclet(info.SessionId) != null)
                {
                    continue;
                }
                CreateChiclet(info.Type, info.SessionId, i, info.ScrolledOnAdd);
            }

            foreach (ChicletInfo info in desired)
            {
                LLChiclet c = FindChiclet(info.SessionId);
                if (c == null)
                {
                    continue;
                }
                if (c.SpeakerCtrl != null && c.ShowSpeaker != info.ShowSpeaker)
                {
                    c.SetShowSpeaker(info.ShowSpeaker);
                }
                if (c.CounterEnabled && c.ShowCounter != info.ShowCounter)
                {
                    c.SetShowCounter(info.ShowCounter);
                }
                if (c.NewMessagesIcon != null && c.NewMessagesIcon.Visible != info.NewMessages)
                {
                    c.SetShowNewMessagesIcon(info.NewMessages);
                }
            }
        }

        private static bool TypeMatches(LLChiclet c, IReadOnlyList<ChicletInfo> desired)
        {
            foreach (ChicletInfo info in desired)
            {
                if (info.SessionId == c.SessionId)
                {
                    return info.Type == c.ChicletType;
                }
            }
            return false;
        }
    }

    /// <summary>
    /// A well (LLSysWellChiclet: the IM well, the notification well): its button is a parameter block of the well
    /// (LLSysWellChiclet::Params::button), created in code, so its rectangle is its parameters' (no XUI layout).
    /// </summary>
    public sealed class LLSysWellChiclet : LLView
    {
        public LLView Button { get; private set; }

        protected internal override void OnPostBuild() => PostBuild();

        public void PostBuild()
        {
            foreach (LLView child in Children)
            {
                if (child.Tag == "button")
                {
                    Button = child;
                    if (child.Node != null)
                    {
                        child.SetRect(XuiParamRect.FromParams(child.Node.Attrs));
                    }
                    break;
                }
            }
        }
    }

    /// <summary>LLChicletBar: the chiclet list, the wells, and its reshape (the chiclet panel shrinks to its minimum
    /// before the bar does).</summary>
    public sealed class LLChicletBar : LLView
    {
        public LLChicletPanel ChicletPanel { get; private set; }
        public LLLayoutStack ToolbarStack { get; private set; }

        // LLChicletBar::reshape's function statics (one bar)
        private int mExtraShrinkWidth;
        private int mMinWidth = -1;

        /// <summary>LLChicletBar::LLChicletBar: buildFromFile("panel_chiclet_bar.xml"); null when it was not generated.</summary>
        public static LLChicletBar Build(ITextMeasure textMeasure = null)
        {
            XuiNode file = XuiFiles.Get("panel_chiclet_bar.xml");
            if (file == null)
            {
                return null;
            }
            var builder = new XuiViewBuilder
            {
                TextMeasure = textMeasure,
                Create = node => node.Tag == "panel" && node.Name == "chiclet_bar" ? new LLChicletBar() : null,
            };
            return builder.Build(file) as LLChicletBar;
        }

        /// <summary>LLChicletBar::postBuild: the stack and the chiclet list (the wells' and the list's visibility come
        /// from the library: <see cref="ShowWellButton"/>).</summary>
        protected internal override void OnPostBuild() => PostBuild();

        public void PostBuild()
        {
            ToolbarStack = FindChild<LLLayoutStack>("toolbar_stack");
            ChicletPanel = FindChild<LLChicletPanel>("chiclet_list");
        }

        /// <summary>LLChicletBar::showWellButton.</summary>
        public void ShowWellButton(string wellName, bool visible)
        {
            LLView panel = FindChild(wellName + "_panel");
            panel?.SetVisible(visible);
        }

        public LLSysWellChiclet Well(string wellName) => FindChild<LLSysWellChiclet>(wellName);

        /// <summary>LLChicletBar::reshape.</summary>
        public override void Reshape(int width, int height, bool calledFromParent = true)
        {
            int currentWidth = Rect.Width;
            int deltaWidth = width - currentWidth;

            // Difference between chiclet bar width required to fit its children and the actual width. (see EXT-991)
            // Positive value means that chiclet bar is not wide enough.
            // Negative value means that there is free space.
            bool shouldBeReshaped = true;

            if (ChicletPanel != null && ToolbarStack != null)
            {
                // Firstly, update layout stack to ensure we deal with correct panel sizes.
                // Force the updating of layout to reset panels collapse factor.
                ToolbarStack.UpdateStackLayout();

                // chiclet bar is narrowed
                if (deltaWidth < 0)
                {
                    if (mExtraShrinkWidth > 0) // not enough space
                    {
                        mExtraShrinkWidth += Math.Abs(deltaWidth);
                        shouldBeReshaped = false;
                    }
                    else
                    {
                        mExtraShrinkWidth = ProcessWidthDecreased(deltaWidth);

                        // increase new width to extra_shrink_width value to not reshape less than chiclet bar minimum
                        width += mExtraShrinkWidth;
                    }
                }
                // chiclet bar is widened
                else
                {
                    if (mExtraShrinkWidth > deltaWidth)
                    {
                        // Still not enough space.
                        // Only subtract the delta from the required delta and don't reshape.
                        mExtraShrinkWidth -= deltaWidth;
                        shouldBeReshaped = false;
                    }
                    else if (mExtraShrinkWidth > 0)
                    {
                        // If we have some extra shrink width let's reduce delta_width & width
                        deltaWidth -= mExtraShrinkWidth;
                        width -= mExtraShrinkWidth;
                        mExtraShrinkWidth = 0;
                    }
                }
            }

            if (shouldBeReshaped)
            {
                base.Reshape(width, height, calledFromParent);
            }
        }

        /// <summary>LLChicletBar::processWidthDecreased.</summary>
        private int ProcessWidthDecreased(int deltaWidth)
        {
            bool stillShouldBeProcessed = true;

            int chicletPanelShrinkHeadroom = GetChicletPanelShrinkHeadroom();

            // Decreasing width of chiclet panel.
            if (chicletPanelShrinkHeadroom > 0)
            {
                // we have some space to decrease chiclet panel
                int shrinkBy = Math.Min(-deltaWidth, chicletPanelShrinkHeadroom);

                // is chiclet panel wide enough to process resizing?
                deltaWidth += chicletPanelShrinkHeadroom;

                stillShouldBeProcessed = deltaWidth < 0;

                LLView parent = ChicletPanel.Parent;
                parent.Reshape(parent.Rect.Width - shrinkBy, parent.Rect.Height);
            }

            int extraShrinkWidth = 0;
            if (stillShouldBeProcessed)
            {
                extraShrinkWidth = -deltaWidth;
            }
            return extraShrinkWidth;
        }

        /// <summary>LLChicletBar::getChicletPanelShrinkHeadroom.</summary>
        private int GetChicletPanelShrinkHeadroom()
        {
            if (mMinWidth < 0)
            {
                mMinWidth = ChicletPanel.GetMinWidth();     // static const S32 min_width
            }
            int curWidth = ChicletPanel.Parent.Rect.Width;
            return curWidth - mMinWidth;
        }
    }
}
