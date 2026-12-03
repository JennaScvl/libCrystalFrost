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

    class SList : public WList
    {
    public:
        void setAllowMultipleSelection(bool allow) { mAllowMultiple = allow; touchRows(); }
        bool getAllowMultipleSelection() const { return mAllowMultiple; }
        void sortByColumnIndex(U32 column, bool ascending)
        {
            if (column < mColumnNames.size())
            {
                sortByColumn(mColumnNames[column], ascending);
            }
        }
        bool selectItemByLabel(const std::string& label, bool case_sensitive, S32 column);
        LLSD getSelectedValue() const { return getValue(); }

    private:
        bool mAllowMultiple = false;
    };

    class SCombo : public WCombo
    {
    public:
        void addSeparator() { add("", LLSD("separator")); }
        void clearRows() { removeall(); }
        LLSD getSelectedValue() const
        {
            return (mIndex >= 0 && mIndex < (S32)mItems.size()) ? mItems[mIndex].mValue : LLSD();
        }
        LLSD getValue() const { return getSelectedValue(); }
        std::string getSimple() const
        {
            return (mIndex >= 0 && mIndex < (S32)mItems.size()) ? mItems[mIndex].mLabel : std::string();
        }
        bool selectByValue(const LLSD& value);
        void setValue(const LLSD& value) { selectByValue(value); }
        void sortByName(bool ascending = true);
        void addXuiItems(const std::string& xml_file, const std::string& widget);
        const std::vector<Item>& items() const { return mItems; }
    };
    typedef SCombo SRadio;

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

    class STexture : public WTexture
    {
    public:
        void setValue(const LLSD& value) { setImageAssetID(value.asUUID()); }
    };

    class SLinkText : public WEditor
    {
    public:
        LLSD sd() const override;
    };

    class SIndicator : public WCtrl
    {
    public:
        void start() {}
        void stop() {}
    };

    LLSD urlSegments(const std::string& text);
    U32 labelGeneration();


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
        void openFloater() { mOpenPending = true; mVisible = true; mClosed = false; }
        virtual void closeFloater();
        void setMinimized(bool minimized);
        bool isShown() const { return mVisible && !mClosed; }
        bool isDead() const { return mClosed; }
        void forceRepublish() { mPublisher.forceAll(); }
        const LLSD& key() const { return mKey; }

        void publish();

        bool applyInput(const LLSD& in);

        void bindControl(const std::string& widget, const std::string& setting);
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
        std::map<std::string, std::string> mControls;
        std::map<std::string, std::string> mEnabledControls;
    };
}
}

#endif
