/*
 * libcrystalfrost - the search window's and the avatar picker's window models (see cf_model_window.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_model_window.h"

#include "llcontrol.h"
#include "llsdutil.h"
#include "llstyle.h"
#include "llurlmatch.h"
#include "llurlregistry.h"
#include "llviewercontrol.h"

#include "cf_ui_model.h"

#include <algorithm>
#include <boost/bind.hpp>

namespace cf
{
namespace search
{
    namespace
    {
        U32 sLabelGeneration = 1;

        void onLabelChanged()
        {
            ++sLabelGeneration;
        }

        LLControlVariable* findControl(const std::string& name)
        {
            LLControlVariable* control = gSavedSettings.getControl(name);
            if (!control)
            {
                control = gSavedPerAccountSettings.getControl(name);
            }
            return control;
        }

        // the renderer's value as the control's type (LLUICtrl::setControlValue via the widget's value)
        LLSD asControlType(LLControlVariable* control, const LLSD& value)
        {
            switch (control->type())
            {
            case TYPE_U32:
            case TYPE_S32:      return LLSD(value.asInteger());
            case TYPE_F32:      return LLSD(value.asReal());
            case TYPE_BOOLEAN:  return LLSD(value.asBoolean());
            case TYPE_STRING:   return LLSD(value.asString());
            default:            return value;
            }
        }
    }

    U32 labelGeneration()
    {
        return sLabelGeneration;
    }

    // port/cf_notify_bridge.cpp segments(): LLTextBase::appendTextImpl's URL pass
    LLSD urlSegments(const std::string& source)
    {
        LLSD out = LLSD::emptyArray();
        std::string text = source;
        LLUrlMatch match;
        while (!text.empty() && LLUrlRegistry::instance().findUrl(text, match, boost::bind(&onLabelChanged), true))
        {
            const size_t start = match.getStart();
            const size_t end = match.getEnd() + 1;
            if (start > 0)
            {
                out.append(LLSD().with("t", text.substr(0, start)));
            }
            const LLStyle::Params style = match.getStyle();
            const bool is_link = !(style.is_link.isProvided() && !style.is_link());
            LLSD seg;
            seg["t"] = match.getLabel() + match.getQuery();
            if (is_link && !match.getUrl().empty())
            {
                seg["u"] = match.getUrl();
            }
            out.append(seg);
            text = end < text.size() ? text.substr(end) : std::string();
        }
        if (!text.empty())
        {
            out.append(LLSD().with("t", text));
        }
        return out;
    }

    LLSD SLinkText::sd() const
    {
        LLSD w = WEditor::sd();
        w["links"] = urlSegments(getText());
        return w;
    }

    // ---- SList / SCombo ----------------------------------------------------------------------------------------------

    bool SList::selectItemByLabel(const std::string& label, bool case_sensitive, S32 column)
    {
        // LLScrollListCtrl::selectItemByLabel: the first row whose column's text matches; the others are deselected
        std::string target = label;
        if (!case_sensitive)
        {
            LLStringUtil::toLower(target);
        }
        const std::string column_name = (column >= 0 && column < (S32)mColumnNames.size()) ? mColumnNames[column]
                                                                                            : llformat("%d", column);
        for (WRow* row : getAllData())
        {
            std::string text = row->column(column_name).asString();
            if (!case_sensitive)
            {
                LLStringUtil::toLower(text);
            }
            if (text == target)
            {
                deselectAllItems(true);
                return selectByValue(row->mValue);
            }
        }
        return false;
    }

    bool SCombo::selectByValue(const LLSD& value)
    {
        const std::string wanted = value.asString();
        for (size_t i = 0; i < mItems.size(); ++i)
        {
            if (mItems[i].mValue.asString() == wanted)
            {
                mIndex = (S32)i;
                return true;
            }
        }
        mIndex = -1;
        return false;
    }

    void SCombo::sortByName(bool ascending)
    {
        LLSD current = getSelectedValue();
        std::stable_sort(mItems.begin(), mItems.end(), [ascending](const Item& a, const Item& b)
        {
            const S32 c = LLStringUtil::compareInsensitive(a.mLabel, b.mLabel);
            return ascending ? c < 0 : c > 0;
        });
        if (current.isDefined())
        {
            selectByValue(current);
        }
    }

    void SCombo::addXuiItems(const std::string& xml_file, const std::string& widget)
    {
        for (const auto& item : cf::group::xuiItems(xml_file, widget))
        {
            if (item.second == "filter_separator")
            {
                addSeparator();
            }
            else
            {
                add(item.first, LLSD(item.second));
            }
        }
    }

    // ---- ModelWindow -------------------------------------------------------------------------------------------------

    void ModelWindow::closeFloater()
    {
        if (mClosed)
        {
            return;
        }
        mClosed = true;
        mVisible = false;
        LLSD message = mKey;
        message["kind"] = "close";
        cf::uimodel::publish(mChannel, message);
    }

    void ModelWindow::setMinimized(bool minimized)
    {
        if (minimized)
        {
            mMinimizePending = true;
        }
    }

    void ModelWindow::bindControl(const std::string& widget, const std::string& setting)
    {
        mControls[widget] = setting;
        refreshControls();
    }

    void ModelWindow::bindEnabled(const std::string& widget, const std::string& setting)
    {
        mEnabledControls[widget] = setting;
        refreshControls();
    }

    void ModelWindow::refreshControls()
    {
        for (const auto& entry : mControls)
        {
            LLControlVariable* control = findControl(entry.second);
            WCtrl* ctrl = mWidgets.findCtrl(entry.first);
            if (!control || !ctrl)
            {
                continue;
            }
            const LLSD value = control->getValue();
            if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
            {
                if (check->get() != value.asBoolean())
                {
                    check->set(value.asBoolean());
                }
            }
            else if (SCombo* combo = dynamic_cast<SCombo*>(ctrl))
            {
                if (combo->getSelectedValue().asString() != value.asString())
                {
                    combo->selectByValue(value);
                }
            }
            else if (WSpin* spin = dynamic_cast<WSpin*>(ctrl))
            {
                spin->set((F32)value.asReal());
            }
        }
        for (const auto& entry : mEnabledControls)
        {
            LLControlVariable* control = findControl(entry.second);
            WCtrl* ctrl = mWidgets.findCtrl(entry.first);
            if (control && ctrl)
            {
                ctrl->setEnabled(control->getValue().asBoolean());
            }
        }
    }

    void ModelWindow::publish()
    {
        if (mClosed)
        {
            return;
        }
        refreshControls();
        bool force = false;
        if (mOpenPending)
        {
            LLSD message = openMessage();
            for (LLSD::map_const_iterator it = mKey.beginMap(); it != mKey.endMap(); ++it)
            {
                message[it->first] = it->second;
            }
            message["kind"] = "open";
            cf::uimodel::publish(mChannel, message);
            mOpenPending = false;
            force = true;
        }
        if (mSeenLabelGeneration != labelGeneration())
        {
            // a URL label (a name) resolved: the texts with links again
            mSeenLabelGeneration = labelGeneration();
            force = true;
        }
        LLSD extra = extraState();
        extra["title"] = mTitle;
        mPublisher.publish(mChannel, mKey, mWidgets, extra, force);
        if (mMinimizePending)
        {
            mMinimizePending = false;
            LLSD message = mKey;
            message["kind"] = "minimize";
            cf::uimodel::publish(mChannel, message);
        }
    }

    bool ModelWindow::applyInput(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "button")
        {
            WButton* button = mWidgets.find<WButton>(in["name"].asString());
            if (button && button->getEnabled() && button->getVisible())
            {
                button->commit();
            }
            return true;
        }
        if (action == "select" || action == "double_click" || action == "check" || action == "sort")
        {
            WList* list = mWidgets.find<WList>(in["list"].asString());
            if (!list || !list->getEnabled())
            {
                return true;
            }
            if (action == "select")
            {
                std::vector<LLSD> ids;
                for (const LLSD& id : llsd::inArray(in["ids"]))
                {
                    ids.push_back(id);
                }
                SList* slist = dynamic_cast<SList*>(list);
                if (slist && !slist->getAllowMultipleSelection() && ids.size() > 1)
                {
                    ids.resize(1);
                }
                list->userSelect(ids);
            }
            else if (action == "double_click")
            {
                list->userDoubleClick(in["row"]);
            }
            else if (action == "check")
            {
                list->userCheck(in["row"], in["value"].asBoolean());
            }
            else
            {
                list->userSort(in["column"].asString(), in["ascending"].asBoolean());
            }
            return true;
        }
        if (action == "edit" || action == "commit")
        {
            const std::string name = in["name"].asString();
            WCtrl* ctrl = mWidgets.findCtrl(name);
            if (!ctrl || !ctrl->getEnabled())
            {
                return true;
            }
            LLSD value;
            bool has_value = false;
            if (WEditor* editor = dynamic_cast<WEditor*>(ctrl))
            {
                editor->userEdit(in["text"].asString());
                if (editor->mKeystroke)
                {
                    editor->mKeystroke();
                }
                value = editor->getText();
                has_value = true;
                if (action == "edit")
                {
                    return true;    // a keystroke: the commit callback runs on Enter (LLLineEditor)
                }
            }
            else if (WCheck* check = dynamic_cast<WCheck*>(ctrl))
            {
                check->set(in["value"].asBoolean());
                check->markDirty();
                value = check->get();
                has_value = true;
            }
            else if (SCombo* scombo = dynamic_cast<SCombo*>(ctrl))
            {
                const S32 index = in["index"].asInteger();
                if (index < 0 || index >= (S32)scombo->items().size() ||
                    scombo->items()[index].mValue.asString() == "separator")
                {
                    return true;
                }
                scombo->setCurrentByIndex(index);
                scombo->markDirty();
                value = scombo->getSelectedValue();
                has_value = true;
            }
            else if (WCombo* combo = dynamic_cast<WCombo*>(ctrl))
            {
                combo->setCurrentByIndex(in["index"].asInteger());
                combo->markDirty();
            }
            else if (WSpin* spin = dynamic_cast<WSpin*>(ctrl))
            {
                F32 v = (F32)in["value"].asReal();
                v = llclamp(v, spin->mMin, spin->mMax);
                spin->set(v);
                spin->markDirty();
                value = v;
                has_value = true;
            }
            // XUI control_name: the control follows the widget (LLUICtrl::setControlValue), then the commit callback
            auto bound = mControls.find(name);
            if (has_value && bound != mControls.end())
            {
                if (LLControlVariable* control = findControl(bound->second))
                {
                    control->setValue(asControlType(control, value));
                }
            }
            ctrl->commit();
            return true;
        }
        return false;
    }
} // namespace search
} // namespace cf
