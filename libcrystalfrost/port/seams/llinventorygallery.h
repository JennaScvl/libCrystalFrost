/**
 * libcrystalfrost seam standing in for newview/llinventorygallery.h.
 *
 * CF-PORT-NEXT(GALLERY): Firestorm's inventory gallery (the thumbnail grid of
 * the inventory's Gallery and Combination views) is not ported. This
 * stand-in is the "inventory_gallery" panel (panel_inventory_gallery.xml is
 * still built from its file) with the state LLPanelMainInventory reads and
 * writes: the filter, the root folder and its navigation history, the sort
 * order, the search type and the filter string, the selection signal. It
 * shows no items (hasVisibleItems() is false), so the Gallery view is empty
 * and the Combination view shows only its list.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLINVENTORYGALLERY_H
#define LL_LLINVENTORYGALLERY_H

#include "llinventoryfilter.h"
#include "llpanel.h"
#include "llscrollcontainer.h"

#include <boost/signals2.hpp>
#include <functional>
#include <list>
#include <memory>

class LLInventoryGallery : public LLPanel
{
public:
    // llinventorygallery.h
    typedef boost::signals2::signal<void(const LLUUID&)> selection_change_signal_t;
    typedef std::function<void(const LLUUID&)> selection_change_callback_t;
    typedef std::function<void()> callback_t;
    typedef boost::signals2::signal<void()> root_changed_signal_t;

    struct Params
        : public LLInitParam::Block<Params, LLPanel::Params>
    {
    };

    LLInventoryGallery(const Params& p = Params()) : LLPanel(), mFilter(std::make_unique<LLInventoryFilter>()) { }

    bool postBuild() override
    {
        mScrollPanel = getChild<LLScrollContainer>("gallery_scroll_panel");
        return true;
    }

    void setFilterSubString(const std::string& string) { mFilterSubString = string; }
    std::string getFilterSubString() { return mFilterSubString; }
    LLInventoryFilter& getFilter() const { return *mFilter; }

    void setRootFolder(const LLUUID cat_id)
    {
        if (mFolderID != cat_id)
        {
            mFolderID = cat_id;
            mRootChangedSignal();
        }
    }
    void updateRootFolder() { }
    LLUUID getRootFolder() { return mFolderID; }
    boost::signals2::connection setRootChangedCallback(callback_t cb) { return mRootChangedSignal.connect(cb); }
    void onForwardFolder() { }
    void onBackwardFolder() { }
    void clearNavigationHistory() { mBackwardFolders.clear(); mForwardFolders.clear(); }
    bool isBackwardAvailable() { return false; }
    bool isForwardAvailable() { return false; }
    void setNavBackwardList(std::list<LLUUID> backward_list) { mBackwardFolders = backward_list; }
    void setNavForwardList(std::list<LLUUID> forward_list) { mForwardFolders = forward_list; }
    std::list<LLUUID> getNavBackwardList() { return mBackwardFolders; }
    std::list<LLUUID> getNavForwardList() { return mForwardFolders; }

    void changeItemSelection(const LLUUID& item_id, bool scroll_to_selection = false) { }
    void scrollToShowItem(const LLUUID& item_id) { }
    boost::signals2::connection setSelectionChangeCallback(selection_change_callback_t cb) { return mSelectionChangeSignal.connect(cb); }
    LLUUID getFirstSelectedItemID() { return LLUUID::null; }

    void setSearchType(LLInventoryFilter::ESearchType type) { mSearchType = type; }
    LLInventoryFilter::ESearchType getSearchType() { return mSearchType; }

    bool areViewsInitialized() { return true; }
    bool hasVisibleItems() { return false; }
    void handleModifiedFilter() { }
    LLScrollContainer* getScrollableContainer() { return mScrollPanel; }

    void setSortOrder(U32 order, bool update = false) { mSortOrder = order; }
    U32 getSortOrder() { return mSortOrder; };

private:
    std::unique_ptr<LLInventoryFilter> mFilter;
    LLScrollContainer* mScrollPanel = nullptr;
    LLUUID mFolderID;
    std::string mFilterSubString;
    std::list<LLUUID> mBackwardFolders;
    std::list<LLUUID> mForwardFolders;
    root_changed_signal_t mRootChangedSignal;
    selection_change_signal_t mSelectionChangeSignal;
    LLInventoryFilter::ESearchType mSearchType = LLInventoryFilter::SEARCHTYPE_NAME;
    U32 mSortOrder = 0;
};

#endif // LL_LLINVENTORYGALLERY_H
