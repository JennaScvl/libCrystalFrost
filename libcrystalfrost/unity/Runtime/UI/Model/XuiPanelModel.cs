// Part of libcrystalfrost.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1 (see LICENSE in the package root).
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.UI.Model
{
    /// <summary>
    /// A ported Firestorm panel class (an LLPanel subclass) running on Unity's main thread and drawn by a Unity window
    /// built from the same XUI. It speaks the common widget model protocol (libcrystalfrost/port/cf_group_model.h
    /// "WIDGETS AND LISTS") in-process: the panel sets its widgets by their XUI names (getChild&lt;T&gt;(name)->set...),
    /// the window takes the changed "state" and "list" messages once a frame (<see cref="TakeMessages"/>) and applies
    /// them with its binder, and the binder's input comes back through <see cref="Input"/>.
    ///
    /// Nothing here waits: input is handled at once on the main thread and the state goes out on the next pump.
    /// One model drives the views under one root view (its panel); a window may bind several (one per panel class).
    /// </summary>
    public abstract class XuiPanelModel
    {
        private readonly Dictionary<string, JsonValue> mWidgets = new();
        private readonly HashSet<string> mDirtyWidgets = new();
        private readonly Dictionary<string, JsonValue> mHeaders = new();
        private readonly HashSet<string> mDirtyHeaders = new();
        private readonly Dictionary<string, List<JsonValue>> mRows = new();
        private readonly Dictionary<string, List<string>> mSelected = new();
        private readonly HashSet<string> mDirtyRows = new();
        private readonly HashSet<string> mDirtySelection = new();
        private readonly List<XuiPanelModel> mChildren = new();

        /// <summary>The XUI name of the view this model drives (the panel's name in its parent's XUI).</summary>
        public string RootName { get; }

        /// <summary>The model's view is visible (LLPanel::getVisible as the window last told it).</summary>
        public bool Visible { get; private set; }

        protected XuiPanelModel(string rootName)
        {
            RootName = rootName;
        }

        /// <summary>A model whose panel is a child of this one's (a tab, a sub panel): it gets the same pumps.</summary>
        public IReadOnlyList<XuiPanelModel> Children => mChildren;

        protected T AddChild<T>(T child) where T : XuiPanelModel
        {
            mChildren.Add(child);
            return child;
        }

        // ---- widget state (getChild<LLUICtrl>(name)->...) -------------------------------------------------------------

        private JsonValue W(string name)
        {
            if (!mWidgets.TryGetValue(name, out JsonValue w))
            {
                mWidgets[name] = w = JsonValue.Object();
            }
            return w;
        }

        private void Put(string name, string key, JsonValue value)
        {
            JsonValue w = W(name);
            JsonValue old = w[key];
            if (old != null && !old.IsNull && old.ToString() == value.ToString())
            {
                return;
            }
            w.Set(key, value);
            mDirtyWidgets.Add(name);
        }

        /// <summary>The last value set for a widget's key (Undefined: never set).</summary>
        protected JsonValue Get(string name, string key) => mWidgets.TryGetValue(name, out JsonValue w) ? w[key] : JsonValue.Undefined;

        public void setVisible(string name, bool visible) => Put(name, "visible", JsonValue.Bool(visible));
        public void setEnabled(string name, bool enabled) => Put(name, "enabled", JsonValue.Bool(enabled));
        public void setToolTip(string name, string tip) => Put(name, "tooltip", JsonValue.String(tip ?? ""));
        /// <summary>A text box's text (LLTextBox::setText).</summary>
        public void setText(string name, string text) => Put(name, "text", JsonValue.String(text ?? ""));
        /// <summary>A button's label (LLButton::setLabel).</summary>
        public void setLabel(string name, string label) => Put(name, "label", JsonValue.String(label ?? ""));
        /// <summary>A check box's or a toggle button's value.</summary>
        public void setValue(string name, bool value) => Put(name, "value", JsonValue.Bool(value));
        /// <summary>A spinner's or slider's value.</summary>
        public void setValue(string name, double value) => Put(name, "value", JsonValue.Number(value));
        public void setMinMax(string name, double min, double max)
        {
            Put(name, "min", JsonValue.Number(min));
            Put(name, "max", JsonValue.Number(max));
        }
        /// <summary>A texture control's image (LLTextureCtrl::setImageAssetID).</summary>
        public void setImage(string name, string imageId) => Put(name, "image_id", JsonValue.String(imageId));
        /// <summary>A colour swatch's colour (LLColorSwatchCtrl::set): linear RGBA 0..1.</summary>
        public void setColor(string name, float r, float g, float b, float a)
        {
            JsonValue c = JsonValue.Array();
            c.Add(JsonValue.Number(r)).Add(JsonValue.Number(g)).Add(JsonValue.Number(b)).Add(JsonValue.Number(a));
            Put(name, "color", c);
        }
        /// <summary>A radio group's or combo box's selected index.</summary>
        public void setIndex(string name, int index) => Put(name, "index", JsonValue.Number(index));
        /// <summary>A line editor's text; rev changes so the window replaces what is shown.</summary>
        public void setEditorText(string name, string text)
        {
            int rev = Get(name, "rev").IsNull ? 1 : Get(name, "rev").AsInt() + 1;
            Put(name, "text", JsonValue.String(text ?? ""));
            Put(name, "rev", JsonValue.Number(rev));
        }
        /// <summary>Any other key of a widget (the window's own visuals read it).</summary>
        public void setProperty(string name, string key, JsonValue value) => Put(name, key, value);

        // ---- lists ---------------------------------------------------------------------------------------------------

        public void setListHeader(string list, string key, JsonValue value)
        {
            if (!mHeaders.TryGetValue(list, out JsonValue h))
            {
                mHeaders[list] = h = JsonValue.Object();
            }
            h.Set(key, value);
            mDirtyHeaders.Add(list);
        }

        /// <summary>The list's comment shown while it is empty (LLFlatListViewEx::setNoItemsCommentText).</summary>
        public void setListComment(string list, string comment) => setListHeader(list, "comment", JsonValue.String(comment ?? ""));

        /// <summary>A list's rows ({id, cols{...}, ...}: the protocol's row) replace the old ones.</summary>
        public void setRows(string list, List<JsonValue> rows)
        {
            mRows[list] = rows ?? new List<JsonValue>();
            mDirtyRows.Add(list);
            mDirtySelection.Add(list);
        }

        public IReadOnlyList<JsonValue> getRows(string list) => mRows.TryGetValue(list, out List<JsonValue> r) ? r : Array.Empty<JsonValue>();

        public void setSelected(string list, IEnumerable<string> ids)
        {
            mSelected[list] = ids == null ? new List<string>() : new List<string>(ids);
            mDirtySelection.Add(list);
        }

        public IReadOnlyList<string> getSelected(string list) => mSelected.TryGetValue(list, out List<string> s) ? s : Array.Empty<string>();

        public static JsonValue Row(string id, params string[] cols)
        {
            JsonValue c = JsonValue.Object();
            for (int i = 0; i + 1 < cols.Length; i += 2)
            {
                c.Set(cols[i], cols[i + 1]);
            }
            return JsonValue.Object().Set("id", id).Set("cols", c);
        }

        // ---- pumps -----------------------------------------------------------------------------------------------------

        /// <summary>Called once a frame before the messages are taken (this model and its children): the panel's
        /// draw()/idle work.</summary>
        protected virtual void onIdle() { }

        /// <summary>The changed state and lists of this model and its children, as protocol messages
        /// ({kind:"state"} / {kind:"list"}), keyed by the model that publishes them.</summary>
        public void TakeMessages(List<(XuiPanelModel model, string json)> into)
        {
            onIdle();
            if (mDirtyWidgets.Count > 0 || mDirtyHeaders.Count > 0)
            {
                JsonValue widgets = JsonValue.Object();
                foreach (string n in mDirtyWidgets)
                {
                    widgets.Set(n, mWidgets[n]);
                }
                JsonValue lists = JsonValue.Object();
                foreach (string n in mDirtyHeaders)
                {
                    lists.Set(n, mHeaders[n]);
                }
                mDirtyWidgets.Clear();
                mDirtyHeaders.Clear();
                into.Add((this, JsonValue.Object().Set("kind", "state").Set("widgets", widgets).Set("lists", lists).ToString()));
            }
            if (mDirtySelection.Count > 0)
            {
                foreach (string list in mDirtySelection)
                {
                    JsonValue m = JsonValue.Object().Set("kind", "list").Set("list", list);
                    if (mDirtyRows.Contains(list))
                    {
                        JsonValue rows = JsonValue.Array();
                        foreach (JsonValue r in getRows(list))
                        {
                            rows.Add(r);
                        }
                        m.Set("rows", rows);
                    }
                    JsonValue sel = JsonValue.Array();
                    foreach (string id in getSelected(list))
                    {
                        sel.Add(JsonValue.String(id));
                    }
                    m.Set("selected", sel);
                    into.Add((this, m.ToString()));
                }
                mDirtyRows.Clear();
                mDirtySelection.Clear();
            }
            foreach (XuiPanelModel c in mChildren)
            {
                c.TakeMessages(into);
            }
        }

        /// <summary>Everything is published again (a window built later starts from the whole state).</summary>
        public void Republish()
        {
            foreach (string n in mWidgets.Keys)
            {
                mDirtyWidgets.Add(n);
            }
            foreach (string n in mHeaders.Keys)
            {
                mDirtyHeaders.Add(n);
            }
            foreach (string n in mRows.Keys)
            {
                mDirtyRows.Add(n);
                mDirtySelection.Add(n);
            }
            foreach (XuiPanelModel c in mChildren)
            {
                c.Republish();
            }
        }

        // ---- input (the binder's actions) ----------------------------------------------------------------------------

        /// <summary>The window's input for a view under this model's root (the protocol's actions).</summary>
        public void Input(string action, JsonValue f)
        {
            switch (action)
            {
                case "button":
                    onButton(f["name"].AsString());
                    break;
                case "commit":
                    if (f.Has("name"))
                    {
                        string name = f["name"].AsString();
                        if (f.Has("index"))
                        {
                            onCommitIndex(name, f["index"].AsInt(), f.Has("value") ? f["value"].AsString() : null);
                        }
                        else if (f.Has("text"))
                        {
                            onCommitText(name, f["text"].AsString());
                        }
                        else if (f["value"].Kind == JsonKind.Bool)
                        {
                            onCommitBool(name, f["value"].AsBool());
                        }
                        else
                        {
                            onCommitValue(name, f["value"].AsDouble());
                        }
                    }
                    break;
                case "edit":
                    onEdit(f["name"].AsString(), f["text"].AsString());
                    break;
                case "select":
                {
                    var ids = new List<string>();
                    foreach (JsonValue id in f["ids"].Items)
                    {
                        ids.Add(id.AsString());
                    }
                    string list = f["list"].AsString();
                    mSelected[list] = ids;     // the user's own selection: not echoed back
                    onSelect(list, ids);
                    break;
                }
                case "double_click":
                    onDoubleClick(f["list"].AsString(), f["row"].AsString());
                    break;
                case "check":
                    onCheckRow(f["list"].AsString(), f["row"].AsString(), f["value"].AsBool());
                    break;
                case "sort":
                    onSort(f["list"].AsString(), f["column"].AsString(), f["ascending"].AsBool());
                    break;
                default:
                    onAction(action, f);
                    break;
            }
        }

        protected virtual void onButton(string name) { }
        protected virtual void onCommitBool(string name, bool value) { }
        protected virtual void onCommitValue(string name, double value) { }
        protected virtual void onCommitText(string name, string text) { }
        protected virtual void onCommitIndex(string name, int index, string value) { }
        protected virtual void onEdit(string name, string text) { }
        protected virtual void onSelect(string list, IReadOnlyList<string> ids) { }
        protected virtual void onDoubleClick(string list, string row) { }
        protected virtual void onCheckRow(string list, string row, bool value) { }
        protected virtual void onSort(string list, string column, bool ascending) { }
        protected virtual void onAction(string action, JsonValue fields) { }

        // ---- menus (a menu_*.xml the window shows for this panel: its gear / sort / context menus) -------------------
        // The window builds the menu from the XUI file and asks the panel, as llui's callback registrars would:
        // on_click (menuClick), on_check / on_enable / on_visible (menuQuery), and the menu code's own
        // setItemVisible / setItemEnabled by item name (menuItemVisible / menuItemEnabled). context: what the menu is
        // for (the right-clicked row's id, the selection), as the menu's mUUIDs.

        /// <summary>The menu files this panel opens, by the button or list that opens them (null: none).</summary>
        public virtual string menuFor(string opener) => null;
        public virtual void menuClick(string menu, string function, string parameter, string context) { }
        public virtual bool? menuQuery(string menu, string function, string parameter, string context) => null;
        public virtual bool? menuItemVisible(string menu, string item, string context) => null;
        public virtual bool? menuItemEnabled(string menu, string item, string context) => null;

        /// <summary>LLPanel::onVisibilityChange / onOpen: the window shows or hides this model's panel.</summary>
        public void SetShown(bool visible)
        {
            if (Visible == visible)
            {
                return;
            }
            Visible = visible;
            onVisibilityChange(visible);
        }

        protected virtual void onVisibilityChange(bool visible) { }
    }
}
