// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using System.Globalization;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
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

    public sealed class LLChiclet : LLView
    {
        public string SessionId { get; private set; } = "";
        public string ChicletType { get; private set; }

        public int DefaultWidth { get; private set; }
        public bool CounterEnabled { get; private set; }
        public bool ShowCounter { get; private set; }
        public bool ShowSpeaker { get; private set; }

        public LLView ChicletButton { get; private set; }
        public LLView NewMessagesIcon { get; private set; }
        public LLView Icon { get; private set; }
        public LLView CounterCtrl { get; private set; }
        public LLView SpeakerCtrl { get; private set; }

        public event Action<LLChiclet> SizeChanged;

        public static bool IsImType(string type)
            => type == "fs_chiclet_im_p2p" || type == "fs_chiclet_im_group" || type == "fs_chiclet_im_adhoc";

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

            c.ShowCounter = t.GetBool("show_counter", true);
            c.DefaultWidth = rect.Width;
            c.CounterEnabled = t.GetBool("enable_counter", false);
            if (!c.CounterEnabled)
            {
                c.ShowCounter = false;
            }

            if (IsImType(type))
            {
                c.ChicletButton = c.AddPart("chiclet_button", "button");
                c.NewMessagesIcon = c.AddPart("new_message_icon", "icon");
                c.Icon = c.AddPart(type == "fs_chiclet_im_group" ? "group_icon" : "avatar_icon", "icon");
                c.CounterCtrl = c.AddPart("unread_notifications", "text");
                c.SpeakerCtrl = c.AddPart("speaker", "output_monitor");
                c.SendChildToFront(c.NewMessagesIcon);
                c.SetShowSpeaker(t.GetBool("show_speaker", false));
            }
            else
            {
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

        public void SetSessionId(string sessionId)
        {
            sessionId ??= "";
            if (!IsImType(ChicletType))
            {
                SetShowNewMessagesIcon(SessionId != sessionId);
            }
            SessionId = sessionId;
        }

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

        public void SetShowNewMessagesIcon(bool show)
        {
            NewMessagesIcon?.SetVisible(show);
            SetRequiredWidth();
        }

        public void SetShowSpeaker(bool show)
        {
            if (SpeakerCtrl == null)
            {
                return;
            }
            ShowSpeaker = show;
            ToggleSpeakerControl();
        }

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

        public void SetShowCounter(bool show)
        {
            if (!CounterEnabled)
            {
                return;
            }
            if (ShowCounter != show)
            {
                ShowCounter = show;
                SetRequiredWidth();
                CounterCtrl?.SetVisible(ShowCounter);
            }
        }
    }

    public sealed class ChicletInfo
    {
        public string SessionId;
        public string Type;
        public bool ShowSpeaker;
        public bool ShowCounter;
        public bool NewMessages;
        public bool ScrolledOnAdd = true;
    }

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

        private bool NeedShowScroll()
        {
            if (Chiclets.Count == 0)
            {
                return false;
            }
            int chickletWidth = Chiclets[Chiclets.Count - 1].Rect.Right - Chiclets[0].Rect.Left;
            return chickletWidth > Rect.Width;
        }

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

        public bool CanScrollLeft()
        {
            if (Chiclets.Count == 0)
            {
                return false;
            }
            return GetChiclet(0).Rect.Left < 0;
        }

        private void Scroll(int offset) => ShiftChiclets(offset);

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

        public void OnLeftScrollClick() => ScrollLeft();

        public void OnRightScrollClick() => ScrollRight();

        public void OnLeftScrollHeldDown()
        {
            int offset = ScrollingOffset;
            ScrollingOffset = ScrollingOffset / ScrollRatio;
            ScrollLeft();
            ScrollingOffset = offset;
        }

        public void OnRightScrollHeldDown()
        {
            int offset = ScrollingOffset;
            ScrollingOffset = ScrollingOffset / ScrollRatio;
            ScrollRight();
            ScrollingOffset = offset;
        }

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

    public sealed class LLChicletBar : LLView
    {
        public LLChicletPanel ChicletPanel { get; private set; }
        public LLLayoutStack ToolbarStack { get; private set; }

        private int mExtraShrinkWidth;
        private int mMinWidth = -1;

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

        protected internal override void OnPostBuild() => PostBuild();

        public void PostBuild()
        {
            ToolbarStack = FindChild<LLLayoutStack>("toolbar_stack");
            ChicletPanel = FindChild<LLChicletPanel>("chiclet_list");
        }

        public void ShowWellButton(string wellName, bool visible)
        {
            LLView panel = FindChild(wellName + "_panel");
            panel?.SetVisible(visible);
        }

        public LLSysWellChiclet Well(string wellName) => FindChild<LLSysWellChiclet>(wellName);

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

        private int GetChicletPanelShrinkHeadroom()
        {
            if (mMinWidth < 0)
            {
                mMinWidth = ChicletPanel.GetMinWidth();
            }
            int curWidth = ChicletPanel.Parent.Rect.Width;
            return curWidth - mMinWidth;
        }
    }
}
