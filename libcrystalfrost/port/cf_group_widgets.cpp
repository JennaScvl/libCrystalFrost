/*
 * libcrystalfrost - the widget models of the group windows (see cf_group_widgets.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_group_widgets.h"

#include "llavatarname.h"
#include "llavatarnamecache.h"
#include "llsdserialize.h"
#include "lluictrlfactory.h"
#include "llxmlnode.h"

#include "cf_ui_model.h"

#include <algorithm>
#include <sstream>

namespace cf
{
namespace group
{
    namespace
    {
        // bumped whenever a name the lists wait for arrives (the lists check theirs at the next publish)
        U32 sNameGeneration = 1;

        std::string notation(const LLSD& sd)
        {
            std::ostringstream out;
            out << LLSDNotationStreamer(sd);
            return out.str();
        }
    }

    void WCtrl::touchOwner()
    {
        if (mOwnerList)
        {
            mOwnerList->touchRows();
        }
    }

    // ---- rows ------------------------------------------------------------------------------------------------------

    void WRow::setSelected(bool selected)
    {
        if (mSelected != selected)
        {
            mSelected = selected;
            if (mList)
            {
                mList->touchSelect();
            }
        }
    }

    void WRow::setColumn(const std::string& name, const LLSD& value)
    {
        if (mColumns.find(name) == mColumns.end())
        {
            mColumnOrder.push_back(name);
        }
        mColumns[name] = value;
        if (mList)
        {
            mList->touchRows();
        }
    }

    // ---- lists -----------------------------------------------------------------------------------------------------

    WList::~WList()
    {
    }

    WRow* WList::insertRow(std::unique_ptr<WRow> row, EAddPosition pos)
    {
        WRow* raw = row.get();
        raw->mList = this;
        if (raw->mCheck)
        {
            raw->mCheck->mOwnerList = this;
        }
        if (pos == ADD_TOP)
        {
            mRows.insert(mRows.begin(), std::move(row));
            touchRows();
        }
        else
        {
            mRows.push_back(std::move(row));    // an append (published as such while nothing else changed)
        }
        return raw;
    }

    WRow* WList::addElement(const LLSD& sd, EAddPosition pos, void* userdata)
    {
        std::unique_ptr<WRow> row(new WRow());
        row->mValue = sd.has("id") ? sd["id"] : sd["value"];
        row->mUserdata = userdata;
        if (sd.has("enabled"))
        {
            row->mEnabled = sd["enabled"].asBoolean();
        }
        const LLSD& columns = sd["columns"];
        for (S32 i = 0; i < (S32)columns.size(); ++i)
        {
            const LLSD& column = columns[i];
            std::string name = column["column"].asString();
            if (name.empty())
            {
                // LLScrollListCtrl: an unnamed column is the list's column at that index
                name = i < (S32)mColumnNames.size() ? mColumnNames[i] : llformat("%d", i);
            }
            const std::string type = column["type"].asString();
            if (type == "checkbox")
            {
                row->mCheck.reset(new WCheck());
                row->mCheck->set(column["value"].asBoolean());
                row->mColumnOrder.push_back(name);
                continue;
            }
            if (type == "icon")
            {
                if (name == "checkbox" || name == "icon")
                {
                    row->mIcon = column["value"].asString();
                }
                row->mColumns[name] = column["value"];
                row->mColumnOrder.push_back(name);
                continue;
            }
            const LLSD& font = column["font"];
            if ((font.isMap() && font["style"].asString() == "BOLD"))
            {
                row->mBold = true;
            }
            row->mColumns[name] = column["value"];
            row->mColumnOrder.push_back(name);
        }
        return insertRow(std::move(row), pos);
    }

    WRow* WList::addSimpleElement(const std::string& text, EAddPosition pos, const LLSD& id)
    {
        std::unique_ptr<WRow> row(new WRow());
        row->mValue = id.isDefined() ? id : LLSD(text);
        const std::string name = mColumnNames.empty() ? std::string("0") : mColumnNames[0];
        row->mColumns[name] = text;
        row->mColumnOrder.push_back(name);
        return insertRow(std::move(row), pos);
    }

    WRow* WList::addNameItem(const LLUUID& agent_id, EAddPosition pos)
    {
        return addNameItemRow(agent_id, LLSD(), false, pos);
    }

    WRow* WList::addNameItemRow(const LLUUID& agent_id, const LLSD& columns, bool bold, EAddPosition pos)
    {
        std::unique_ptr<WRow> row(new WRow());
        row->mValue = agent_id;
        row->mNameId = agent_id;
        row->mNameColumn = "name";
        row->mBold = bold;
        row->mColumnOrder.push_back("name");
        for (LLSD::map_const_iterator it = columns.beginMap(); it != columns.endMap(); ++it)
        {
            row->mColumns[it->first] = it->second;
            row->mColumnOrder.push_back(it->first);
        }
        return insertRow(std::move(row), pos);
    }

    void WList::removeNameItem(const LLUUID& agent_id)
    {
        S32 index = getItemIndex(LLSD(agent_id));
        if (index >= 0)
        {
            deleteSingleItem(index);
        }
    }

    void WList::deleteAllItems()
    {
        mRows.clear();
        mComment.clear();
        touchRows();
        touchSelect();
    }

    void WList::deleteSelectedItems()
    {
        mRows.erase(std::remove_if(mRows.begin(), mRows.end(), [](const std::unique_ptr<WRow>& row) { return row->mSelected; }),
                    mRows.end());
        touchRows();
        touchSelect();
    }

    void WList::deleteSingleItem(S32 index)
    {
        if (index >= 0 && index < (S32)mRows.size())
        {
            mRows.erase(mRows.begin() + index);
            touchRows();
            touchSelect();
        }
    }

    S32 WList::getItemIndex(const LLSD& value) const
    {
        const std::string wanted = value.asString();
        for (size_t i = 0; i < mRows.size(); ++i)
        {
            if (mRows[i]->mValue.asString() == wanted)
            {
                return (S32)i;
            }
        }
        return -1;
    }

    S32 WList::getItemIndex(const WRow* row) const
    {
        for (size_t i = 0; i < mRows.size(); ++i)
        {
            if (mRows[i].get() == row)
            {
                return (S32)i;
            }
        }
        return -1;
    }

    std::vector<WRow*> WList::getAllData() const
    {
        std::vector<WRow*> rows;
        rows.reserve(mRows.size());
        for (const auto& row : mRows)
        {
            rows.push_back(row.get());
        }
        return rows;
    }

    std::vector<WRow*> WList::getAllSelected() const
    {
        std::vector<WRow*> rows;
        for (const auto& row : mRows)
        {
            if (row->mSelected)
            {
                rows.push_back(row.get());
            }
        }
        return rows;
    }

    WRow* WList::getFirstSelected() const
    {
        for (const auto& row : mRows)
        {
            if (row->mSelected)
            {
                return row.get();
            }
        }
        return nullptr;
    }

    S32 WList::getFirstSelectedIndex() const
    {
        for (size_t i = 0; i < mRows.size(); ++i)
        {
            if (mRows[i]->mSelected)
            {
                return (S32)i;
            }
        }
        return -1;
    }

    S32 WList::getNumSelected() const
    {
        S32 count = 0;
        for (const auto& row : mRows)
        {
            count += row->mSelected ? 1 : 0;
        }
        return count;
    }

    void WList::deselectRow(WRow* row)
    {
        if (row->mSelected)
        {
            row->mSelected = false;
            mSelectionChanged = true;
            touchSelect();
        }
    }

    void WList::selectRow(WRow* row)
    {
        if (!row->mSelected)
        {
            row->mSelected = true;
            mSelectionChanged = true;
            touchSelect();
        }
    }

    void WList::commitIfChanged()
    {
        if (mSelectionChanged)
        {
            mDirty = true;
            mSelectionChanged = false;
            if (mCommit)
            {
                mCommit();
            }
        }
    }

    bool WList::selectByValue(const LLSD& value)
    {
        // LLScrollListCtrl::setSelectedByValue(value, true): the only selected row (single selection lists), the first
        // enabled row with that value; commits when the selection changed (setCommitOnSelectionChange)
        deselectAllItems(true);
        const std::string wanted = value.asString();
        bool found = false;
        for (const auto& row : mRows)
        {
            if (row->mEnabled && row->mValue.asString() == wanted)
            {
                selectRow(row.get());
                found = true;
                break;
            }
        }
        if (mCommitOnSelectionChange)
        {
            commitIfChanged();
        }
        return found;
    }

    void WList::deselectAllItems(bool no_commit_on_change)
    {
        for (const auto& row : mRows)
        {
            deselectRow(row.get());
        }
        if (mCommitOnSelectionChange && !no_commit_on_change)
        {
            commitIfChanged();
        }
    }

    std::vector<WRow*> WList::sortedRows() const
    {
        std::vector<WRow*> rows;
        for (const auto& row : mRows)
        {
            if (rowPassesFilter(row.get()))
            {
                rows.push_back(row.get());
            }
        }
        if (!mSortColumn.empty())
        {
            const std::string column = mSortColumn;
            const bool ascending = mSortAscending;
            std::stable_sort(rows.begin(), rows.end(), [&column, ascending](const WRow* a, const WRow* b)
            {
                const std::string va = (a->mNameColumn == column && a->mNameId.notNull()) ? avatarName(a->mNameId) : a->column(column).asString();
                const std::string vb = (b->mNameColumn == column && b->mNameId.notNull()) ? avatarName(b->mNameId) : b->column(column).asString();
                const S32 order = LLStringUtil::compareDict(va, vb);
                return ascending ? order < 0 : order > 0;
            });
        }
        return rows;
    }

    bool WList::selectFirstItem()
    {
        // LLScrollListCtrl::selectFirstItem: the first row of the list's (sorted) order when it is enabled
        std::vector<WRow*> rows = sortedRows();
        bool success = false;
        bool first_item = true;
        for (WRow* row : rows)
        {
            if (first_item && row->mEnabled)
            {
                selectRow(row);
                success = true;
            }
            else
            {
                deselectRow(row);
            }
            first_item = false;
        }
        if (mCommitOnSelectionChange)
        {
            commitIfChanged();
        }
        return success;
    }

    void WList::sortOnce(S32 column, bool ascending)
    {
        // LLScrollListCtrl::sortOnce: the rows' order changes (this list is never resorted afterwards)
        const std::string name = column >= 0 && column < (S32)mColumnNames.size() ? mColumnNames[column] : std::string("name");
        std::stable_sort(mRows.begin(), mRows.end(), [&name, ascending](const std::unique_ptr<WRow>& a, const std::unique_ptr<WRow>& b)
        {
            const S32 order = LLStringUtil::compareDict(a->column(name).asString(), b->column(name).asString());
            return ascending ? order < 0 : order > 0;
        });
        touchRows();
    }

    void WList::setFilterString(const std::string& filter)
    {
        // LLScrollListCtrl::setFilterString: a changed filter deselects every row
        if (mFilter == filter)
        {
            return;
        }
        mFilter = filter;
        for (const auto& row : mRows)
        {
            row->mSelected = false;
        }
        touchRows();
        touchSelect();
    }

    bool WList::rowPassesFilter(const WRow* row) const
    {
        if (mFilter.empty())
        {
            return true;
        }
        std::string value = (row->mNameColumn == mFilterColumn && row->mNameId.notNull()) ? avatarName(row->mNameId)
                                                                                           : row->column(mFilterColumn).asString();
        std::string filter = mFilter;
        LLStringUtil::toUpper(value);
        LLStringUtil::toUpper(filter);
        return value.find(filter) != std::string::npos;
    }

    void WList::userSelect(const std::vector<LLSD>& values)
    {
        std::set<std::string> wanted;
        for (const LLSD& value : values)
        {
            wanted.insert(value.asString());
        }
        for (const auto& row : mRows)
        {
            if (row->mEnabled && wanted.count(row->mValue.asString()) > 0)
            {
                selectRow(row.get());
            }
            else
            {
                deselectRow(row.get());
            }
        }
        // LLScrollListCtrl::handleMouseUp: a click in the list always commits
        mSelectionChanged = false;
        mDirty = true;
        if (mCommit)
        {
            mCommit();
        }
    }

    void WList::userDoubleClick(const LLSD& value)
    {
        // the double-clicked row is the selection (its first click selected it)
        const std::string wanted = value.asString();
        for (const auto& row : mRows)
        {
            if (row->mValue.asString() == wanted)
            {
                selectRow(row.get());
            }
            else
            {
                deselectRow(row.get());
            }
        }
        commitIfChanged();
        if (mDoubleClick)
        {
            mDoubleClick();
        }
    }

    void WList::userCheck(const LLSD& value, bool on)
    {
        // a click on a row's check box: LLScrollListCtrl selects the row, then the box toggles and commits
        const std::string wanted = value.asString();
        WRow* target = nullptr;
        for (const auto& row : mRows)
        {
            if (row->mValue.asString() == wanted && row->mCheck)
            {
                target = row.get();
                break;
            }
        }
        if (!target || !target->mCheck->getEnabled())
        {
            return;
        }
        for (const auto& row : mRows)
        {
            if (row.get() == target)
            {
                selectRow(row.get());
            }
            else
            {
                deselectRow(row.get());
            }
        }
        commitIfChanged();
        target->mCheck->set(on);
        target->mCheck->setTentative(false);
        target->mCheck->markDirty();
        target->mCheck->commit();
    }

    void WList::userSort(const std::string& column, bool ascending)
    {
        sortByColumn(column, ascending);
    }

    void WList::requestName(const LLUUID& id) const
    {
        if (mPendingNames.insert(id).second)
        {
            LLAvatarNameCache::get(id, [](const LLUUID&, const LLAvatarName&) { ++sNameGeneration; });
        }
    }

    void WList::checkPendingNames()
    {
        if (mSeenNameGeneration == sNameGeneration)
        {
            return;
        }
        mSeenNameGeneration = sNameGeneration;
        bool arrived = false;
        for (auto it = mPendingNames.begin(); it != mPendingNames.end(); )
        {
            if (!avatarName(*it).empty())
            {
                it = mPendingNames.erase(it);
                arrived = true;
            }
            else
            {
                ++it;
            }
        }
        if (arrived)
        {
            touchRows();
        }
    }

    LLSD WList::rowsSd(size_t from) const
    {
        LLSD rows = LLSD::emptyArray();
        for (size_t i = from; i < mRows.size(); ++i)
        {
            const WRow* row = mRows[i].get();
            if (!rowPassesFilter(row))
            {
                continue;
            }
            LLSD r;
            r["id"] = row->mValue.asString();
            LLSD cols = LLSD::emptyMap();
            for (const auto& column : row->mColumns)
            {
                cols[column.first] = column.second.isUUID() ? LLSD(column.second.asString()) : column.second;
            }
            if (row->mNameId.notNull())
            {
                std::string name = avatarName(row->mNameId);
                if (name.empty())
                {
                    requestName(row->mNameId);
                }
                cols[row->mNameColumn] = name;
            }
            r["cols"] = cols;
            if (!row->mEnabled)
            {
                r["enabled"] = false;
            }
            if (row->mBold)
            {
                r["bold"] = true;
            }
            if (!row->mIcon.empty())
            {
                r["icon"] = row->mIcon;
            }
            if (!row->mColor.empty())
            {
                r["color"] = row->mColor;
            }
            if (row->mCheck)
            {
                r["check"] = row->mCheck->sd();
            }
            rows.append(r);
        }
        return rows;
    }

    LLSD WList::headerSd() const
    {
        LLSD w = WCtrl::sd();
        w["comment"] = mComment;
        w["sort"] = mSortColumn;
        w["ascending"] = mSortAscending;
        w["filter"] = mFilter;
        return w;
    }

    // ---- widget sets -----------------------------------------------------------------------------------------------

    LLSD WidgetSet::sd() const
    {
        LLSD widgets = LLSD::emptyMap();
        for (const auto& widget : mWidgets)
        {
            if (dynamic_cast<const WList*>(widget.second.get()))
            {
                continue;
            }
            widgets[widget.first] = widget.second->sd();
        }
        return widgets;
    }

    // ---- publishing ------------------------------------------------------------------------------------------------

    void WindowPublisher::publish(const std::string& channel, const LLSD& key, const WidgetSet& widgets, const LLSD& extra,
                                  bool force)
    {
        force = force || mForce;
        mForce = false;

        LLSD state = extra.isMap() ? extra : LLSD::emptyMap();
        state["widgets"] = widgets.sd();
        LLSD lists = LLSD::emptyMap();
        for (const auto& entry : widgets.lists())
        {
            lists[entry.first] = entry.second->headerSd();
        }
        state["lists"] = lists;
        const std::string text = notation(state);
        if (force || text != mLastState)
        {
            mLastState = text;
            LLSD message = state;
            for (LLSD::map_const_iterator it = key.beginMap(); it != key.endMap(); ++it)
            {
                message[it->first] = it->second;
            }
            message["kind"] = "state";
            cf::uimodel::publish(channel, message);
        }

        for (const auto& entry : widgets.lists())
        {
            WList* list = entry.second;
            // names that arrived since: the rows waiting for them change
            if (list->hasPendingNames())
            {
                list->checkPendingNames();
            }
            LLSD message;
            bool send = false;
            if (force || list->mContentRev != list->mPublishedContentRev)
            {
                message["rows"] = list->rowsSd(0);
                message["rev"] = (S32)list->mContentRev;
                send = true;
            }
            else if (list->mRows.size() > list->mPublishedCount)
            {
                message["append"] = list->rowsSd(list->mPublishedCount);
                message["rev"] = (S32)list->mContentRev;
                send = true;
            }
            else if (list->mRows.size() < list->mPublishedCount)
            {
                message["rows"] = list->rowsSd(0);
                message["rev"] = (S32)list->mContentRev;
                send = true;
            }
            if (send || list->mSelectRev != list->mPublishedSelectRev)
            {
                LLSD selected = LLSD::emptyArray();
                for (const WRow* row : list->getAllSelected())
                {
                    selected.append(row->mValue.asString());
                }
                message["selected"] = selected;
                send = true;
            }
            if (!send)
            {
                continue;
            }
            list->mPublishedContentRev = list->mContentRev;
            list->mPublishedSelectRev = list->mSelectRev;
            list->mPublishedCount = list->mRows.size();
            for (LLSD::map_const_iterator it = key.beginMap(); it != key.endMap(); ++it)
            {
                message[it->first] = it->second;
            }
            message["kind"] = "list";
            message["list"] = entry.first;
            cf::uimodel::publish(channel, message);
        }
    }

    // ---- XUI strings -----------------------------------------------------------------------------------------------

    namespace
    {
        std::map<std::string, std::string> sXuiCache;

        LLXMLNodePtr findNamed(const LLXMLNodePtr& node, const std::string& name)
        {
            for (LLXMLNodePtr child = node->getFirstChild(); child.notNull(); child = child->getNextSibling())
            {
                std::string child_name;
                if (child->getAttributeString("name", child_name) && child_name == name)
                {
                    return child;
                }
                LLXMLNodePtr found = findNamed(child, name);
                if (found.notNull())
                {
                    return found;
                }
            }
            return LLXMLNodePtr();
        }

        std::string trimmed(std::string text)
        {
            LLStringUtil::trim(text);
            return text;
        }
    }

    std::string xuiString(const std::string& xml_file, const std::string& name, const std::string& panel,
                          const LLStringUtil::format_map_t& args)
    {
        const std::string key = xml_file + "|" + panel + "|" + name;
        auto found = sXuiCache.find(key);
        std::string value;
        if (found != sXuiCache.end())
        {
            value = found->second;
        }
        else
        {
            LLXMLNodePtr root;
            if (LLUICtrlFactory::getLayeredXMLNode(xml_file, root) && root.notNull())
            {
                LLXMLNodePtr scope = panel.empty() ? root : findNamed(root, panel);
                if (scope.notNull())
                {
                    for (LLXMLNodePtr child = scope->getFirstChild(); child.notNull(); child = child->getNextSibling())
                    {
                        const std::string tag = child->getName() ? child->getName()->mString : std::string();
                        if (tag != "string" && tag.find(".string") == std::string::npos)
                        {
                            continue;
                        }
                        std::string child_name;
                        if (child->getAttributeString("name", child_name) && child_name == name)
                        {
                            if (!child->getAttributeString("value", value))
                            {
                                value = child->getTextContents();
                            }
                            break;
                        }
                    }
                }
            }
            value = trimmed(value);
            sXuiCache[key] = value;
        }
        if (!args.empty())
        {
            LLStringUtil::format(value, args);
        }
        return value;
    }

    std::string xuiLabel(const std::string& xml_file, const std::string& widget)
    {
        const std::string key = xml_file + "|#label|" + widget;
        auto found = sXuiCache.find(key);
        if (found != sXuiCache.end())
        {
            return found->second;
        }
        std::string value;
        LLXMLNodePtr root;
        if (LLUICtrlFactory::getLayeredXMLNode(xml_file, root) && root.notNull())
        {
            LLXMLNodePtr node = findNamed(root, widget);
            if (node.notNull())
            {
                if (!node->getAttributeString("label", value) && !node->getAttributeString("value", value))
                {
                    value = node->getTextContents();
                }
            }
        }
        value = trimmed(value);
        sXuiCache[key] = value;
        return value;
    }

    std::vector<std::pair<std::string, std::string>> xuiItems(const std::string& xml_file, const std::string& widget)
    {
        std::vector<std::pair<std::string, std::string>> items;
        LLXMLNodePtr root;
        if (LLUICtrlFactory::getLayeredXMLNode(xml_file, root) && root.notNull())
        {
            LLXMLNodePtr node = findNamed(root, widget);
            if (node.notNull())
            {
                for (LLXMLNodePtr child = node->getFirstChild(); child.notNull(); child = child->getNextSibling())
                {
                    const std::string tag = child->getName() ? child->getName()->mString : std::string();
                    if (tag != "combo_item" && tag.find(".item") == std::string::npos)
                    {
                        continue;
                    }
                    std::string label;
                    std::string value;
                    if (!child->getAttributeString("label", label))
                    {
                        label = child->getTextContents();
                    }
                    child->getAttributeString("value", value);
                    items.emplace_back(trimmed(label), value);
                }
            }
        }
        return items;
    }

    std::string xuiTitle(const std::string& xml_file)
    {
        const std::string key = xml_file + "|#title";
        auto found = sXuiCache.find(key);
        if (found != sXuiCache.end())
        {
            return found->second;
        }
        std::string value;
        LLXMLNodePtr root;
        if (LLUICtrlFactory::getLayeredXMLNode(xml_file, root) && root.notNull())
        {
            root->getAttributeString("title", value);
        }
        sXuiCache[key] = value;
        return value;
    }

    std::string avatarName(const LLUUID& id)
    {
        LLAvatarName av_name;
        if (LLAvatarNameCache::get(id, &av_name))
        {
            return av_name.getCompleteName();
        }
        return std::string();
    }
} // namespace group
} // namespace cf
