/*
 * libcrystalfrost - the widget models of the group windows (port/cf_group_model.h).
 *
 * Firestorm's group panels (llpanelgroup*.cpp, llpanelgroupinvite.cpp, llpanelgroupbulk*.cpp, fsfloatergrouptitles.cpp,
 * llfloatergroups.cpp) read and set llui widgets: check boxes, combo boxes, spinners, line and text editors, buttons,
 * text boxes and scroll lists. Here they are not built by llui. Each widget is a small model with the calls those
 * panels make (set/get, setEnabled/setVisible, isDirty/resetDirty, addElement/getAllSelected/selectByID ...), so the
 * panels' code stays Firestorm's; a window publishes its widgets' values to the renderer, which draws its own
 * windows, and the renderer's input is applied to the widgets as llui applies a user's input (the value changes, the
 * widget becomes dirty, the commit callback runs).
 *
 * A window owns its widgets by name (WidgetSet: Firestorm's getChild<T>("name")); the names are Firestorm's widget
 * names, which the protocol uses. Scroll lists are published separately (they can be long): a list publishes its
 * rows when its content changed, or only the rows appended since the last publish while it fills.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_GROUP_WIDGETS_H
#define CF_GROUP_WIDGETS_H

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "llsd.h"
#include "lluuid.h"
#include "llstring.h"
#include "llui.h"

namespace cf
{
namespace group
{

    class WList;

    class WCtrl
    {
    public:
        virtual ~WCtrl() {}

        void setVisible(bool visible) { mVisible = visible; }
        bool getVisible() const { return mVisible; }
        void setEnabled(bool enabled) { mEnabled = enabled; touchOwner(); }
        bool getEnabled() const { return mEnabled; }
        bool isDirty() const { return mDirty; }
        void resetDirty() { mDirty = false; }
        void setTabStop(bool) {}
        void setFocus(bool) {}
        void setToolTip(const std::string& tip) { mToolTip = tip; }

        void markDirty() { mDirty = true; }

        std::function<void()> mCommit;
        void commit() { if (mCommit) mCommit(); }
        template<class F> void setCommitCallback(F cb) { mCommit = cb; }

        WList* mOwnerList = nullptr;
        void touchOwner();

        virtual LLSD sd() const
        {
            LLSD w;
            w["visible"] = mVisible;
            w["enabled"] = mEnabled;
            if (!mToolTip.empty())
            {
                w["tooltip"] = mToolTip;
            }
            return w;
        }

    protected:
        bool mVisible = true;
        bool mEnabled = true;
        bool mDirty = false;
        std::string mToolTip;
    };

    // LLButton
    class WButton : public WCtrl
    {
    public:
        void setLabel(const std::string& label) { mLabel = label; }
        const std::string& getLabel() const { return mLabel; }
        void setLabelArg(const std::string& key, const std::string& text)
        {
            mArgs[key] = text;
        }
        void setTemplate(const std::string& text) { mLabel = text; }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            std::string label = mLabel;
            if (!mArgs.empty())
            {
                LLStringUtil::format(label, mArgs);
            }
            w["label"] = label;
            return w;
        }

    private:
        std::string mLabel;
        LLStringUtil::format_map_t mArgs;
    };

    class WText : public WCtrl
    {
    public:
        void setText(const std::string& text) { mText = text; mArgs.clear(); mTemplated = false; }
        void setValue(const LLSD& value) { setText(value.asString()); }
        std::string getText() const
        {
            if (!mTemplated)
            {
                return mText;
            }
            std::string text = mText;
            LLStringUtil::format(text, mArgs);
            return text;
        }
        LLSD getValue() const { return getText(); }
        void clear() { setText(""); }
        void setTemplate(const std::string& text) { mText = text; mTemplated = true; }
        void setTextArg(const std::string& key, const std::string& text)
        {
            mTemplated = true;
            mArgs[key] = text;
        }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            w["text"] = getText();
            return w;
        }

    private:
        std::string mText;
        bool mTemplated = false;
        LLStringUtil::format_map_t mArgs;
    };

    class WEditor : public WCtrl
    {
    public:
        void setText(const std::string& text) { mText = text; ++mRev; }
        void setValue(const LLSD& value) { setText(value.asString()); }
        const std::string& getText() const { return mText; }
        LLSD getValue() const { return mText; }
        void clear() { setText(""); }
        void setParseURLs(bool parse) { mParseUrls = parse; }
        void onTabInto() {}
        void userEdit(const std::string& text) { mText = text; mDirty = true; }
        std::function<void()> mKeystroke;
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            w["text"] = mText;
            w["rev"] = mRev;
            if (mParseUrls)
            {
                w["links"] = true;
            }
            return w;
        }

    private:
        std::string mText;
        S32 mRev = 0;
        bool mParseUrls = false;
    };

    class WCheck : public WCtrl
    {
    public:
        void set(bool value) { mValue = value; touchOwner(); }
        bool get() const { return mValue; }
        void setValue(const LLSD& value) { mValue = value.asBoolean(); touchOwner(); }
        LLSD getValue() const { return mValue; }
        void setTentative(bool tentative) { mTentative = tentative; touchOwner(); }
        bool getTentative() const { return mTentative; }
        void setLabel(const std::string& label) { mLabel = label; }
        const std::string& getLabel() const { return mLabel; }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            w["value"] = mValue;
            if (mTentative)
            {
                w["tentative"] = true;
            }
            return w;
        }

    private:
        bool mValue = false;
        bool mTentative = false;
        std::string mLabel;
    };

    class WSpin : public WCtrl
    {
    public:
        void set(F32 value) { mValue = value; }
        F32 get() const { return mValue; }
        void setPrecision(S32) {}
        void setLimits(F32 min_value, F32 max_value) { mMin = min_value; mMax = max_value; }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            w["value"] = mValue;
            w["min"] = mMin;
            w["max"] = mMax;
            return w;
        }
        F32 mMin = 0.f;
        F32 mMax = 99999.f;

    private:
        F32 mValue = 0.f;
    };

    class WCombo : public WCtrl
    {
    public:
        struct Item
        {
            std::string mLabel;
            LLSD        mValue;
        };

        void add(const std::string& label, const LLSD& value = LLSD(), EAddPosition pos = ADD_BOTTOM)
        {
            Item item{ label, value };
            if (pos == ADD_TOP)
            {
                mItems.insert(mItems.begin(), item);
                if (mIndex >= 0)
                {
                    ++mIndex;
                }
            }
            else
            {
                mItems.push_back(item);
            }
        }
        void clear() { mIndex = -1; }
        void removeall() { mItems.clear(); mIndex = -1; }
        S32 getItemCount() const { return (S32)mItems.size(); }
        bool setCurrentByIndex(S32 index)
        {
            if (index < 0 || index >= (S32)mItems.size())
            {
                return false;
            }
            mIndex = index;
            return true;
        }
        S32 getCurrentIndex() const { return mIndex; }
        bool setCurrentByID(const LLUUID& id)
        {
            for (size_t i = 0; i < mItems.size(); ++i)
            {
                if (mItems[i].mValue.asUUID() == id)
                {
                    mIndex = (S32)i;
                    return true;
                }
            }
            return false;
        }
        LLUUID getCurrentID() const
        {
            return (mIndex >= 0 && mIndex < (S32)mItems.size()) ? mItems[mIndex].mValue.asUUID() : LLUUID::null;
        }
        bool selectFirstItem() { return setCurrentByIndex(0); }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            LLSD items = LLSD::emptyArray();
            for (const Item& item : mItems)
            {
                LLSD i;
                i["label"] = item.mLabel;
                i["value"] = item.mValue.asString();
                items.append(i);
            }
            w["items"] = items;
            w["index"] = mIndex;
            return w;
        }

    protected:
        std::vector<Item> mItems;
        S32 mIndex = -1;
    };

    class WTexture : public WCtrl
    {
    public:
        void setImageAssetID(const LLUUID& id) { mImageId = id; mItemId.setNull(); }
        const LLUUID& getImageAssetID() const { return mImageId; }
        const LLUUID& getImageItemID() const { return mItemId; }
        void setImageAssetName(const std::string& name) { mImageId.setNull(); mImageName = name; }
        std::string getDefaultImageName() const { return "Generic_Group_Large"; }
        void setAllowLocalTexture(bool) {}
        void setBakeTextureEnabled(bool) {}
        void setCanApplyImmediately(bool) {}
        void pick(const LLUUID& item_id, const LLUUID& asset_id) { mItemId = item_id; mImageId = asset_id; mDirty = true; }
        LLSD sd() const override
        {
            LLSD w = WCtrl::sd();
            w["image_id"] = mImageId;
            w["default"] = mImageName;
            return w;
        }

    private:
        LLUUID mImageId;
        LLUUID mItemId;
        std::string mImageName = "Generic_Group_Large";
    };


    class WList;

    class WRow
    {
    public:
        const LLSD& getValue() const { return mValue; }
        LLUUID getUUID() const { return mValue.asUUID(); }
        void* getUserdata() const { return mUserdata; }
        void setEnabled(bool enabled) { mEnabled = enabled; }
        bool getEnabled() const { return mEnabled; }
        bool getSelected() const { return mSelected; }
        void setSelected(bool selected);
        LLSD column(const std::string& name) const
        {
            auto it = mColumns.find(name);
            return it != mColumns.end() ? it->second : LLSD();
        }
        void setColumn(const std::string& name, const LLSD& value);
        WCheck* getCheck() const { return mCheck.get(); }
        S32 getNumColumns() const { return (S32)mColumnOrder.size(); }

        LLSD                                mValue;
        std::map<std::string, LLSD>         mColumns;
        std::vector<std::string>            mColumnOrder;
        std::string                         mNameColumn;
        LLUUID                              mNameId;
        std::string                         mIcon;
        bool                                mBold = false;
        std::string                         mColor;
        std::unique_ptr<WCheck>             mCheck;
        void*                               mUserdata = nullptr;
        bool                                mEnabled = true;
        bool                                mSelected = false;
        WList*                              mList = nullptr;
    };

    class WList : public WCtrl
    {
    public:
        typedef std::function<void()> callback_t;

        WList() {}
        ~WList() override;

        WRow* addElement(const LLSD& row, EAddPosition pos = ADD_BOTTOM, void* userdata = nullptr);
        WRow* addSimpleElement(const std::string& text, EAddPosition pos = ADD_BOTTOM, const LLSD& id = LLSD());
        WRow* addNameItem(const LLUUID& agent_id, EAddPosition pos = ADD_BOTTOM);
        WRow* addNameItemRow(const LLUUID& agent_id, const LLSD& columns, bool bold = false, EAddPosition pos = ADD_BOTTOM);
        void removeNameItem(const LLUUID& agent_id);

        void deleteAllItems();
        void clearRows() { deleteAllItems(); }
        void deleteSelectedItems();
        void deleteSingleItem(S32 index);
        S32 getItemCount() const { return (S32)mRows.size(); }
        bool isEmpty() const { return mRows.empty(); }
        S32 getItemIndex(const LLSD& value) const;
        S32 getItemIndex(const WRow* row) const;
        std::vector<WRow*> getAllData() const;
        std::vector<WRow*> getAllSelected() const;
        WRow* getFirstSelected() const;
        S32 getFirstSelectedIndex() const;
        S32 getNumSelected() const;
        bool hasSelectedItem() const { return getNumSelected() > 0; }
        LLSD getValue() const { WRow* row = getFirstSelected(); return row ? row->mValue : LLSD(); }
        LLUUID getCurrentID() const { return getValue().asUUID(); }
        LLUUID getStringUUIDSelectedItem() const { return getValue().asUUID(); }
        bool selectByID(const LLUUID& id) { return selectByValue(LLSD(id)); }
        bool selectByValue(const LLSD& value);
        void deselectAllItems(bool no_commit_on_change = false);
        bool selectFirstItem();
        bool getCanSelect() const { return true; }
        void scrollToShowSelected() {}

        void setCommentText(const std::string& text) { mComment = text; touchRows(); }

        void sortByColumn(const std::string& name, bool ascending) { mSortColumn = name; mSortAscending = ascending; touchSort(); }
        void sortOnce(S32 column, bool ascending);
        const std::string& getSortColumnName() const { return mSortColumn; }
        bool getSortAscending() const { return mSortAscending; }
        void setNeedsSort(bool) {}
        void updateSort() {}
        void setColumnOrder(const std::vector<std::string>& columns) { mColumnNames = columns; }

        void setFilterColumn(const std::string& column) { mFilterColumn = column; }
        void setFilterString(const std::string& filter);
        bool rowPassesFilter(const WRow* row) const;

        void setCommitOnSelectionChange(bool commit) { mCommitOnSelectionChange = commit; }
        void setCommitCallback(callback_t cb) { mCommit = cb; }
        void commitIfChanged();
        void setDoubleClickCallback(callback_t cb) { mDoubleClick = cb; }

        S32 mLastUpdateFrame = 1;

        void userSelect(const std::vector<LLSD>& values);
        void userDoubleClick(const LLSD& value);
        void userCheck(const LLSD& value, bool on);
        void userSort(const std::string& column, bool ascending);

        LLSD rowsSd(size_t from) const;
        LLSD headerSd() const;
        U32 mContentRev = 1;
        U32 mSelectRev = 1;
        U32 mPublishedContentRev = 0;
        U32 mPublishedSelectRev = 0;
        size_t mPublishedCount = 0;
        void touchRows() { ++mContentRev; }
        void touchSelect() { ++mSelectRev; }
        void touchSort() { ++mContentRev; }

        void requestName(const LLUUID& id) const;
        bool hasPendingNames() const { return !mPendingNames.empty(); }
        void checkPendingNames();
        U32 mSeenNameGeneration = 0;

        std::vector<std::unique_ptr<WRow>> mRows;
        std::string mComment;
        std::string mSortColumn;
        bool mSortAscending = true;
        std::string mFilterColumn;
        std::string mFilter;
        std::vector<std::string> mColumnNames;

    private:
        WRow* insertRow(std::unique_ptr<WRow> row, EAddPosition pos);
        std::vector<WRow*> sortedRows() const;

        void deselectRow(WRow* row);
        void selectRow(WRow* row);

        callback_t mCommit;
        callback_t mDoubleClick;
        mutable std::set<LLUUID> mPendingNames;
        bool mCommitOnSelectionChange = false;
        bool mSelectionChanged = false;
    };


    class WidgetSet
    {
    public:
        template<class T> T* get(const std::string& name)
        {
            auto found = mWidgets.find(name);
            if (found != mWidgets.end())
            {
                return dynamic_cast<T*>(found->second.get());
            }
            T* widget = new T();
            mWidgets[name].reset(widget);
            if (WList* list = dynamic_cast<WList*>(static_cast<WCtrl*>(widget)))
            {
                mLists[name] = list;
            }
            return widget;
        }
        template<class T> T* find(const std::string& name) const
        {
            auto found = mWidgets.find(name);
            return found != mWidgets.end() ? dynamic_cast<T*>(found->second.get()) : nullptr;
        }
        WCtrl* findCtrl(const std::string& name) const
        {
            auto found = mWidgets.find(name);
            return found != mWidgets.end() ? found->second.get() : nullptr;
        }

        LLSD sd() const;
        const std::map<std::string, WList*>& lists() const { return mLists; }

    private:
        std::map<std::string, std::unique_ptr<WCtrl>> mWidgets;
        std::map<std::string, WList*> mLists;
    };


    class WindowPublisher
    {
    public:
        void publish(const std::string& channel, const LLSD& key, const WidgetSet& widgets, const LLSD& extra, bool force);
        void forceAll() { mForce = true; }

    private:
        std::string mLastState;
        bool mForce = true;
    };

    std::string xuiString(const std::string& xml_file, const std::string& name, const std::string& panel = "",
                          const LLStringUtil::format_map_t& args = LLStringUtil::format_map_t());
    std::string xuiLabel(const std::string& xml_file, const std::string& widget);
    std::vector<std::pair<std::string, std::string>> xuiItems(const std::string& xml_file, const std::string& widget);
    std::string xuiTitle(const std::string& xml_file);

    std::string avatarName(const LLUUID& id);
}
}

#endif
