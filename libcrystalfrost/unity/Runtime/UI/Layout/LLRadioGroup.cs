// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    public sealed class LLRadioGroup : LLUICtrl
    {
        private string mFont;
        private int mSelectedIndex = -1;
        private bool mAllowDeselect;
        private readonly List<LLRadioCtrl> mRadioButtons = new();

        public IReadOnlyList<LLRadioCtrl> RadioButtons => mRadioButtons;

        public int SelectedIndex => mSelectedIndex;

        public event Action<LLRadioGroup, int> Committed;

        protected internal override void Construct()
        {
            mFont = Provided("font") ? PS("font") : "SansSerifSmall";
            mAllowDeselect = PB("allow_deselect");
        }

        protected internal override void InitFromParams()
        {
            foreach (XuiParam item in Node.Params)
            {
                if (item.Tag != "item" && item.Tag != "radio_item")
                {
                    continue;
                }
                IReadOnlyDictionary<string, string> itemAttrs = ItemParams(item);

                var p = new LLUIParams("radio_item");
                foreach (KeyValuePair<string, string> kv in itemAttrs)
                {
                    p.Set(kv.Key, kv.Value);
                }
                if (!itemAttrs.ContainsKey("font"))
                {
                    // apply radio group font by default
                    p.Set("font", mFont);
                    foreach (KeyValuePair<string, string> kv in Node.Attrs)
                    {
                        if (kv.Key.StartsWith("font.", StringComparison.Ordinal))
                        {
                            p.Set(kv.Key, kv.Value);
                        }
                    }
                }
                if (FromXui)
                {
                    p.Rect = ApplyXuiLayout(itemAttrs, this, out string layout);
                    p.Set("layout", layout);
                }
                else
                {
                    p.Rect = XuiParamRect.FromParams(itemAttrs);
                }
                p.Name = itemAttrs.TryGetValue("name", out string name) ? name : null;
                LLRadioCtrl radio = LLUIFactory.Create<LLRadioCtrl>(p, Ui, this);
                radio.FromXui = FromXui;
                mRadioButtons.Add(radio);
            }

            // call this *after* setting up mRadioButtons so we can handle setValue() calls
            base.InitFromParams();
        }

        private static IReadOnlyDictionary<string, string> ItemParams(XuiParam item)
        {
            var attrs = new Dictionary<string, string>(StringComparer.Ordinal);
            Flatten(item, "", attrs);
            if (!string.IsNullOrEmpty(item.Text) && !attrs.ContainsKey("value"))
            {
                attrs["value"] = item.Text;
            }
            if (attrs.TryGetValue("initial_value", out string initial))
            {
                attrs.Remove("initial_value");
                attrs["value"] = initial;
            }
            return attrs;
        }

        private static void Flatten(XuiParam param, string prefix, Dictionary<string, string> attrs)
        {
            foreach (KeyValuePair<string, string> kv in param.Attrs)
            {
                attrs[prefix + kv.Key] = kv.Value;
            }
            foreach (XuiParam child in param.Children)
            {
                string tag = child.Tag;
                int dot = tag.IndexOf('.');
                if (dot >= 0 && (tag.Substring(0, dot) == "radio_item" || tag.Substring(0, dot) == "item"))
                {
                    tag = tag.Substring(dot + 1);
                }
                Flatten(child, prefix + tag + ".", attrs);
            }
        }

        protected internal override void OnPostBuild()
        {
        }

        public void SetIndexEnabled(int index, bool enabled)
        {
            int count = 0;
            foreach (LLRadioCtrl child in mRadioButtons)
            {
                if (count == index)
                {
                    child.Enabled = enabled;
                    if (index == mSelectedIndex && !enabled)
                    {
                        SetSelectedIndex(-1);
                    }
                    break;
                }
                count++;
            }
            count = 0;
            if (mSelectedIndex < 0)
            {
                // Set to highest enabled value < index,
                // or lowest value above index if none lower are enabled
                // or 0 if none are enabled
                foreach (LLRadioCtrl child in mRadioButtons)
                {
                    if (count >= index && mSelectedIndex >= 0)
                    {
                        break;
                    }
                    if (child.Enabled)
                    {
                        SetSelectedIndex(count);
                    }
                    count++;
                }
                if (mSelectedIndex < 0)
                {
                    SetSelectedIndex(0);
                }
            }
        }

        public bool SetSelectedIndex(int index)
        {
            if (mRadioButtons.Count <= index)
            {
                return false;
            }
            if (index < -1)
            {
                // less then minimum value
                return false;
            }
            if (index < 0 && mSelectedIndex >= 0 && !mAllowDeselect)
            {
                // -1 is "nothing selected"
                return false;
            }
            if (mSelectedIndex >= 0)
            {
                mRadioButtons[mSelectedIndex].Value = false;
            }
            mSelectedIndex = index;
            if (mSelectedIndex >= 0)
            {
                mRadioButtons[mSelectedIndex].Value = true;
            }
            return true;
        }

        public void OnClickButton(LLRadioCtrl clickedRadio)
        {
            int index = mRadioButtons.IndexOf(clickedRadio);
            if (index < 0)
            {
                return;
            }
            if (index == mSelectedIndex && mAllowDeselect)
            {
                // don't select anything
                SetSelectedIndex(-1);
            }
            else
            {
                SetSelectedIndex(index);
            }
            // BUG: Calls click callback even if button didn't actually change
            Committed?.Invoke(this, mSelectedIndex);
        }

        public void SetValue(string value)
        {
            for (int i = 0; i < mRadioButtons.Count; i++)
            {
                if (mRadioButtons[i].Payload == value)
                {
                    SetSelectedIndex(i);
                    return;
                }
            }
            // string not found, try integer
            SetSelectedIndex(int.TryParse(value, out int index) ? index : -1);
        }
    }

    public sealed class LLRadioCtrl : LLCheckBoxCtrl
    {
        public string Payload { get; private set; }

        protected internal override void Construct()
        {
            base.Construct();
            // use name as default "Value" for backwards compatibility
            Payload = Provided("value") ? PS("value") : Name;
        }

        protected internal override void OnPostBuild()
        {
            // Old-style radio_item used the text contents to indicate the label,
            // but new-style radio_item uses label attribute.
            if (Value)
            {
                SetLabel("true");
            }
        }
    }
}
