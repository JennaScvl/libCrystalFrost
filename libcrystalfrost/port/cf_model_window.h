/*
 * libcrystalfrost - a renderer-built window's model for the search window and the avatar picker (port/cf_search_model.h).
 *
 * The widget models are the group windows' (port/cf_group_widgets.h: Firestorm's widget calls on small models published
 * to the renderer by name). This adds the few widget calls the search floater and the avatar picker make that the group
 * panels don't (LLSearchComboBox, LLRadioGroup, LLIconCtrl, a texture's setValue, LLComboBox's separators and
 * getSimple/getSelectedValue, LLScrollListCtrl's multiple selection and sortByColumnIndex / selectItemByLabel), the
 * XUI "control_name" / "enabled_control" bindings of those floaters' widgets to settings, and the window's life
 * (LLFloater's open / close / minimize / title) and publishing, as the group windows' ModelWindow does it.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_MODEL_WINDOW_H
#define CF_MODEL_WINDOW_H

#include "cf_group_widgets.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace cf
{
namespace search
{
    using cf::group::WCtrl;
    using cf::group::WButton;
    using cf::group::WText;
    using cf::group::WEditor;
    using cf::group::WCheck;
    using cf::group::WSpin;
    using cf::group::WCombo;
    using cf::group::WTexture;
    using cf::group::WList;
    using cf::group::WRow;
    using cf::group::WidgetSet;
    using cf::group::WindowPublisher;

    // LLScrollListCtrl calls the group lists don't have
    class SList : public WList
    {
    public:
        void setAllowMultipleSelection(bool allow) { mAllowMultiple = allow; touchRows(); }
        bool getAllowMultipleSelection() const { return mAllowMultiple; }
        // LLScrollListCtrl::sortByColumnIndex: the column at that index of the XUI's columns
        void sortByColumnIndex(U32 column, bool ascending)
        {
            if (column < mColumnNames.size())
            {
                sortByColumn(mColumnNames[column], ascending);
            }
        }
        // LLScrollListCtrl::selectItemByLabel(label, case_sensitive, column)
        bool selectItemByLabel(const std::string& label, bool case_sensitive, S32 column);
        LLSD getSelectedValue() const { return getValue(); }

    private:
        bool mAllowMultiple = false;
    };

    // LLComboBox / LLRadioGroup calls the group combo boxes don't have. A separator is an item with an empty label and
    // the value "separator" (LLComboBox::addSeparator); the renderer draws a line.
    class SCombo : public WCombo
    {
    public:
        void addSeparator() { add("", LLSD("separator")); }
        void clearRows() { removeall(); }
        // the current item's value (LLComboBox::getSelectedValue / getValue, LLRadioGroup::getValue)
        LLSD getSelectedValue() const
        {
            return (mIndex >= 0 && mIndex < (S32)mItems.size()) ? mItems[mIndex].mValue : LLSD();
        }
        LLSD getValue() const { return getSelectedValue(); }
        // LLComboBox::getSimple: the current item's label
        std::string getSimple() const
        {
            return (mIndex >= 0 && mIndex < (S32)mItems.size()) ? mItems[mIndex].mLabel : std::string();
        }
        // LLComboBox::setValue / selectByValue: the item with that value (as a string), else none
        bool selectByValue(const LLSD& value);
        void setValue(const LLSD& value) { selectByValue(value); }
        // LLComboBox::sortByName (the labels, case-insensitive)
        void sortByName(bool ascending = true);
        // the XUI's items (combo_box.item / radio_item: label, value)
        void addXuiItems(const std::string& xml_file, const std::string& widget);
        const std::vector<Item>& items() const { return mItems; }
    };
    typedef SCombo SRadio;

    // LLSearchComboBox: a line editor with the search history as its drop-down items
    class SSearchCombo : public WEditor
    {
    public:
        void add(const std::string& item) { mItems.push_back(item); }
        void removeall() { mItems.clear(); }
        std::string getSimple() const { return getText(); }
        void focusTextEntry() { mFocusRequested = true; }
        bool takeFocusRequest() { bool f = mFocusRequested; mFocusRequested = false; return f; }
        LLSD sd() const override
        {
            LLSD w = WEditor::sd();
            LLSD items = LLSD::emptyArray();
            for (const std::string& item : mItems)
            {
                items.append(item);
            }
            w["items"] = items;
            return w;
        }

    private:
        std::vector<std::string> mItems;
        bool mFocusRequested = false;
    };

    // LLIconCtrl: an image name (Parcel_PG_Dark ...)
    class SIcon : public WCtrl
    {
    public:
        void setValue(const LLSD& value) { mImage = value.asString(); }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            w["image"] = mImage;
            return w;
        }

    private:
        std::string mImage;
    };

    // LLTextureCtrl::setValue (a texture id; an undefined LLSD: none)
    class STexture : public WTexture
    {
    public:
        void setValue(const LLSD& value) { setImageAssetID(value.asUUID()); }
    };

    // LLTextEditor with parse_urls: its text and, for the renderer, the text split at Firestorm's URLs (LLUrlRegistry:
    // names, SLURLs) into [{t, u?}] segments ("links")
    class SLinkText : public WEditor
    {
    public:
        LLSD sd() const override;
    };

    // LLLoadingIndicator
    class SIndicator : public WCtrl
    {
    public:
        void start() {}
        void stop() {}
    };

    // LLTextBase::appendTextImpl's URL pass: the text before each URL, then its label. A label that resolves later (a
    // name) republishes the windows (labelChanged()).
    LLSD urlSegments(const std::string& text);
    U32 labelGeneration();

    // ---- a renderer window's life and its publishing (the group windows' ModelWindow, port/cf_group_windows.cpp) ----

    class ModelWindow
    {
    public:
        ModelWindow(const std::string& channel, const LLSD& key) : mChannel(channel), mKey(key) {}
        virtual ~ModelWindow() {}

        WidgetSet& widgets() { return mWidgets; }
        virtual LLSD extraState() { return LLSD::emptyMap(); }
        virtual LLSD openMessage() { return LLSD::emptyMap(); }
        virtual void draw() {}

        void setTitle(const std::string& title) { mTitle = title; }
        // LLFloater::openFloater: shown (again) in front
        void openFloater() { mOpenPending = true; mVisible = true; mClosed = false; }
        // LLFloater::closeFloater: the renderer hides the window
        virtual void closeFloater();
        // LLFloater::setMinimized(true)
        void setMinimized(bool minimized);
        bool isShown() const { return mVisible && !mClosed; }
        bool isDead() const { return mClosed; }
        void forceRepublish() { mPublisher.forceAll(); }
        const LLSD& key() const { return mKey; }

        void publish();

        // the common input of the widgets (a button runs its commit callback when it is enabled and visible; editors,
        // check boxes, combo boxes, spinners, the lists). A widget bound to a setting ("control_name") writes the
        // setting first. Returns false for actions it doesn't handle.
        bool applyInput(const LLSD& in);

        // XUI control_name: the widget shows the setting; the user's change writes it
        void bindControl(const std::string& widget, const std::string& setting);
        // XUI enabled_control: the widget is enabled while the (boolean) setting is
        void bindEnabled(const std::string& widget, const std::string& setting);

    protected:
        void refreshControls();

        std::string mChannel;
        LLSD        mKey;
        std::string mTitle;
        bool        mOpenPending = false;
        bool        mClosed = false;
        bool        mVisible = false;
        bool        mMinimizePending = false;
        U32         mSeenLabelGeneration = 0;
        WidgetSet   mWidgets;
        WindowPublisher mPublisher;
        std::map<std::string, std::string> mControls;   // widget -> setting
        std::map<std::string, std::string> mEnabledControls;
    };
} // namespace search
} // namespace cf

#endif // CF_MODEL_WINDOW_H
