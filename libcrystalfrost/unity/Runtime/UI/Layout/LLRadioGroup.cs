// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of the geometry of llui's llradiogroup.cpp: LLRadioGroup (an invisible view holding its radio buttons) and
// LLRadioCtrl (a check box per <radio_item>, laid out against the group by LLView::applyXUILayout). The selection
// rules (one selected, setIndexEnabled, allow_deselect) are here too; the renderer draws the items' check boxes.

using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.UI.Xui;

namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>LLRadioGroup.</summary>
    public sealed class LLRadioGroup : LLUICtrl
    {
        private string mFont;
        private int mSelectedIndex = -1;
        private bool mAllowDeselect;
        private readonly List<LLRadioCtrl> mRadioButtons = new();

        /// <summary>The radio buttons, in the XUI's order.</summary>
        public IReadOnlyList<LLRadioCtrl> RadioButtons => mRadioButtons;

        /// <summary>LLRadioGroup::getSelectedIndex (-1: nothing selected).</summary>
        public int SelectedIndex => mSelectedIndex;

        /// <summary>The user picked an item (LLRadioGroup::onClickButton's commit): the group and its new index.</summary>
        public event Action<LLRadioGroup, int> Committed;

        /// <summary>LLRadioGroup::LLRadioGroup.</summary>
        protected internal override void Construct()
        {
            // mFont(p.font.isProvided() ? p.font() : LLFontGL::getFontSansSerifSmall())
            mFont = Provided("font") ? PS("font") : "SansSerifSmall";
            mAllowDeselect = PB("allow_deselect");
        }

        /// <summary>LLRadioGroup::initFromParams: one LLRadioCtrl per item, then LLUICtrl::initFromParams.</summary>
        protected internal override void InitFromParams()
        {
            foreach (XuiParam item in Node.Params)
            {
                // Multiple<ItemParams> items("item"), synonym "radio_item"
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
                // item_params.from_xui = p.from_xui; if (p.from_xui) applyXUILayout(item_params, this);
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
                // LLUICtrlFactory::create<LLRadioCtrl>(item_params, this)
                LLRadioCtrl radio = LLUIFactory.Create<LLRadioCtrl>(p, Ui, this);
                radio.FromXui = FromXui;
                mRadioButtons.Add(radio);
            }

            // call this *after* setting up mRadioButtons so we can handle setValue() calls
            base.InitFromParams();
        }

        /// <summary>
        /// An item's parameters as LLXUIParser reads the &lt;radio_item&gt; element into ItemParams: its attributes
        /// and its parameter children ("label_text", "check_button", ...) flattened to "a.b" keys, its text contents
        /// as "value". ItemParams::value has the synonym "initial_value", so that is the item's value too (not the
        /// check box's initial state).
        /// </summary>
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
                // "<radio_item.label_text>" inside <radio_item>: a param of the item
                int dot = tag.IndexOf('.');
                if (dot >= 0 && (tag.Substring(0, dot) == "radio_item" || tag.Substring(0, dot) == "item"))
                {
                    tag = tag.Substring(dot + 1);
                }
                Flatten(child, prefix + tag + ".", attrs);
            }
        }

        /// <summary>LLRadioGroup::postBuild.</summary>
        protected internal override void OnPostBuild()
        {
            // mRadioButtons[0]->setTabStop(true): focus only
        }

        /// <summary>LLRadioGroup::setIndexEnabled.</summary>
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

        /// <summary>LLRadioGroup::setSelectedIndex (the model's value; no commit).</summary>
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

        /// <summary>LLRadioGroup::onClickButton: the user clicked one of the radio buttons.</summary>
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

        /// <summary>LLRadioGroup::setValue: the item whose payload is <paramref name="value"/>, else an index.</summary>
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

    /// <summary>LLRadioCtrl (llradiogroup.cpp): a check box with the radio images and its payload.</summary>
    public sealed class LLRadioCtrl : LLCheckBoxCtrl
    {
        /// <summary>LLRadioCtrl::getPayload: the item's value (its name when it has none).</summary>
        public string Payload { get; private set; }

        /// <summary>LLRadioCtrl::LLRadioCtrl.</summary>
        protected internal override void Construct()
        {
            base.Construct();
            // use name as default "Value" for backwards compatibility
            Payload = Provided("value") ? PS("value") : Name;
        }

        /// <summary>LLRadioCtrl::postBuild.</summary>
        protected internal override void OnPostBuild()
        {
            // Old-style radio_item used the text contents to indicate the label,
            // but new-style radio_item uses label attribute.
            // (getValue() is the check box's state: LLSD(true).asString() is "true", LLSD(false)'s is "".)
            if (Value)
            {
                SetLabel("true");
            }
        }
    }
}
