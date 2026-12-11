"""Re-runnable: port Firestorm's navigation bar (llnavigationbar, lllocationinputctrl, llfavoritesbar,
llsearchcombobox, llteleporthistory(storage), lllocationhistory, lllandmarkactions, llurllineeditorctrl) into port/,
verbatim but for the marked cuts and the renderer's hooks (port/cf_navbar_model.h)."""
import os, shutil, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fixlib import FixFile
from portlib import FS, LIB, read, write

# the seams these replace (kept, not deleted)
OLD = "M:/Projects/libCrystalFrost_step5_removed/navbar_seams_2026-11-23/"
os.makedirs(OLD, exist_ok=True)
for n in ("llfavoritesbar.h", "lllandmarkactions.h"):
    if os.path.exists(LIB + "port/seams/" + n):
        shutil.move(LIB + "port/seams/" + n, OLD + n)

NAMES = ("llnavigationbar", "lllocationinputctrl", "llfavoritesbar", "llsearchcombobox", "llteleporthistory",
         "llteleporthistorystorage", "lllocationhistory", "lllandmarkactions", "llurllineeditorctrl")
for n in NAMES:
    for e in (".h", ".cpp"):
        write(LIB + "port/" + n + e, read(FS + n + e))


# ---- llnavigationbar ---------------------------------------------------------------------------------------------
H = FixFile(LIB + "port/llnavigationbar.h")
H.rep("""    LLView* getView();      // for RLVa to disable "Home" button
""", """    LLView* getView();      // for RLVa to disable "Home" button

    // libcrystalfrost: the renderer's input (port/cf_navbar_model.h). The back / forward buttons were held down or
    // pulled down in the renderer: LLPullButton's held-down and click-dragging callbacks both end in
    // showTeleportHistoryMenu(); the renderer draws the menu and owns the mouse, so llui's mouse-up hand-off
    // (onNavigationButtonHeldUp) runs at once.
    void fsShowTeleportHistoryMenu(LLUICtrl* btn_ctrl);
""")
H.save()

C = FixFile(LIB + "port/llnavigationbar.cpp")
C.rep(" * @file llnavigationbar.cpp\n",
      " * @file llnavigationbar.cpp\n * libcrystalfrost: Firestorm's navigation bar, verbatim but for the marked cuts (CF-PORT-NEXT / CF-CUT) and\n"
      " * the renderer's hook at the end (port/cf_navbar_model.h).\n")
C.rep('#include "llurldispatcher.h"\n', '// CF-CUT(UI): #include "llurldispatcher.h" (not used here)\n')
C.rep('#include "llhints.h"\n', '// CF-CUT(UI): #include "llhints.h" (the first-run hints are not ported)\n')
C.rep('    LLHints::getInstance()->registerHintTarget("nav_bar",mView->getHandle());\n',
      '    // CF-CUT(UI): LLHints::getInstance()->registerHintTarget("nav_bar",mView->getHandle()); (the first-run hints)\n')
C.rep('#include "rlvhandler.h"\n', '#include "rlvhandler.h"\n#include "cf_chat_model.h"    // libcrystalfrost: the renderer\'s windows (cf::chat::showWindow)\n')
C.rep("""    LLFloaterReg::showInstance(gSavedSettings.getBOOL("FSUseFSLegacySearch") ? "search" : "legacy_search", key);
""", """    // libcrystalfrost: the search window is the renderer's (port/cf_search_model.h; cf::chat routes the floater names)
    //LLFloaterReg::showInstance(gSavedSettings.getBOOL("FSUseFSLegacySearch") ? "search" : "legacy_search", key);
    cf::chat::showWindow(gSavedSettings.getBOOL("FSUseFSLegacySearch") ? "search" : "legacy_search", key, false, true);
""")
C.s = C.s.rstrip("\n") + """

// libcrystalfrost: the renderer's input (port/cf_navbar_model.h)
void LLNavigationBar::fsShowTeleportHistoryMenu(LLUICtrl* btn_ctrl)
{
    showTeleportHistoryMenu(btn_ctrl);
    if (mHistoryMenuConnection.connected())
    {
        onNavigationButtonHeldUp(dynamic_cast<LLButton*>(btn_ctrl));
    }
}
"""
C.save()

# ---- lllocationinputctrl -----------------------------------------------------------------------------------------
H = FixFile(LIB + "port/lllocationinputctrl.h")
H.rep('#include "llpathfindingnavmesh.h"\n',
      '// CF-PORT-NEXT(PATHFINDING): #include "llpathfindingnavmesh.h" (pathfinding is not ported)\n')
H.rep("    LLPathfindingNavMesh::navmesh_slot_t mNavMeshSlot;\n",
      "    // CF-PORT-NEXT(PATHFINDING): LLPathfindingNavMesh::navmesh_slot_t mNavMeshSlot;\n"
      "    boost::signals2::connection mNavMeshSlot;\n")
H.save()

C = FixFile(LIB + "port/lllocationinputctrl.cpp")
C.rep(" * @file lllocationinputctrl.cpp\n",
      " * @file lllocationinputctrl.cpp\n * libcrystalfrost: Firestorm's location input, verbatim but for the marked cuts (CF-PORT-NEXT / CF-CUT).\n")
for inc in ('#include "llpathfindingnavmesh.h"\n', '#include "llpathfindingnavmeshstatus.h"\n'):
    C.rep(inc, "// CF-PORT-NEXT(PATHFINDING): " + inc)
C.rep('#include "llpathfindingmanager.h"\n', '// CF-PORT-NEXT(PATHFINDING): #include "llpathfindingmanager.h"\n', 2)
C.rep('#include "llmenuoptionpathfindingrebakenavmesh.h"   // <FS:Zi> Pathfinding rebake functions\n',
      '// CF-PORT-NEXT(PATHFINDING): #include "llmenuoptionpathfindingrebakenavmesh.h"   // <FS:Zi> Pathfinding rebake functions\n')
C.rep('#include "llmenuoptionpathfindingrebakenavmesh.h"\n',
      '// CF-PORT-NEXT(PATHFINDING): #include "llmenuoptionpathfindingrebakenavmesh.h"\n')
C.rep('#include "fsfloaterplacedetails.h"\n',
      '#include "fsfloaterplacedetails.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n')
C.rep("""    LLUI::getInstance()->mHelpImpl->showTopic(mMaturityHelpTopic);
""", """    // CF-PORT-NEXT(HELP): LLUI::getInstance()->mHelpImpl->showTopic(mMaturityHelpTopic); (the help browser is not ported)
    cf::menu::notPorted("Location bar: maturity rating help");
""")
C.rep("""    mIsNavMeshDirty = pNavMeshStatus.isValid() && (pNavMeshStatus.getStatus() != LLPathfindingNavMeshStatus::kComplete);
    refreshParcelIcons();
""", """    // CF-PORT-NEXT(PATHFINDING): the region's navmesh status (pathfinding is not ported; never called)
    // mIsNavMeshDirty = pNavMeshStatus.isValid() && (pNavMeshStatus.getStatus() != LLPathfindingNavMeshStatus::kComplete);
    // refreshParcelIcons();
""")
C.comment_out("        if (LLPathfindingManager::getInstance() != NULL)\n        {\n            LLMenuOptionPathfindingRebakeNavmesh::getInstance()->sendRequestRebakeNavmesh();",
              "            LLMenuOptionPathfindingRebakeNavmesh::getInstance()->sendRequestRebakeNavmesh();\n        }",
              "PATHFINDING", "the navmesh rebake request")
C.comment_out("        mNavMeshSlot = LLPathfindingManager::getInstance()->registerNavMeshListenerForRegion(",
              "        LLPathfindingManager::getInstance()->requestGetNavMeshForRegion(currentRegion, true);",
              "PATHFINDING", "the region's navmesh status listener (pathfinding is not ported)")
C.comment_out("        if(LLMenuOptionPathfindingRebakeNavmesh::getInstance()->isRebakeNeeded())",
              "            LLMenuOptionPathfindingRebakeNavmesh::getInstance()->rebakeNavmesh();",
              "PATHFINDING", "the navmesh rebake")
C.save()

# ---- llfavoritesbar ----------------------------------------------------------------------------------------------
H = FixFile(LIB + "port/llfavoritesbar.h")
H.rep("""    void showDragMarker(bool show) { mShowDragMarker = show; }
""", """    void showDragMarker(bool show) { mShowDragMarker = show; }

    // libcrystalfrost: the renderer's input (port/cf_navbar_model.h). The renderer lays the landmark buttons and the
    // chevron out itself (updateButtons / createButton with its own text widths), so it names a landmark by its
    // inventory item id, gives right-click points in the bar's coordinates and says which item is the first of the
    // overflow menu (mFirstDropDownItem as its layout computed it).
    const LLInventoryModel::item_array_t& fsItems() const { return mItems; }
    bool fsBarLabelVisible() const { return mBarLabel && mBarLabel->getVisible(); }
    void fsButtonClick(const LLUUID& id) { onButtonClick(id); }
    void fsButtonRightClick(const LLUUID& id, S32 x, S32 y) { onButtonRightClick(id, this, x, y, MASK_NONE); }
    void fsMoreClicked(S32 first_drop_down_item);
""")
H.save()

C = FixFile(LIB + "port/llfavoritesbar.cpp")
C.rep('#include "lleventtimer.h"\n', '#include "lleventtimer.h"\n#include "cf_chat_model.h"    // libcrystalfrost: the renderer\'s windows (cf::chat::showWindow)\n')
C.rep("""                LLFloaterReg::showInstance("world_map", "center");
""", """                // libcrystalfrost: the world map is the renderer's (port/cf_world_map_model.h)
                //LLFloaterReg::showInstance("world_map", "center");
                cf::chat::showWindow("world_map", "center", false, true);
""")
C.rep(" * @file llfavoritesbar.cpp\n",
      " * @file llfavoritesbar.cpp\n * libcrystalfrost: Firestorm's favorites bar, verbatim but for the marked cuts (CF-PORT-NEXT / CF-CUT) and\n"
      " * the renderer's hook at the end (port/cf_navbar_model.h).\n")
C.s = C.s.rstrip("\n") + """

// libcrystalfrost: the renderer's input (port/cf_navbar_model.h): the chevron was clicked; the renderer's
// updateButtons left the items from first_drop_down_item on for the overflow menu
void LLFavoritesBarCtrl::fsMoreClicked(S32 first_drop_down_item)
{
    if (first_drop_down_item != mFirstDropDownItem)
    {
        mFirstDropDownItem = first_drop_down_item;
        mUpdateDropDownItems = true;
    }
    onMoreTextBoxClicked();
}
"""
C.save()

# ---- the drag and drop seam: what the favorites bar calls (no drag runs here)
D = FixFile(LIB + "port/seams/lltooldraganddrop.h")
if "setEndDragCallback" not in D.s:
    D.rep("""    bool handleHover(S32 x, S32 y, MASK mask) { return false; }
""", """    bool handleHover(S32 x, S32 y, MASK mask) { return false; }
    // lltooldraganddrop.h (the favorites bar). CF-PORT-NEXT(DRAGDROP): no drag starts, so the end-drag signal
    // never fires
    void beginDrag(EDragAndDropType type,
                   const LLUUID& cargo_id,
                   ESource source,
                   const LLUUID& source_id = LLUUID::null,
                   const LLUUID& object_id = LLUUID::null) {}
    typedef boost::signals2::signal<void ()> enddrag_signal_t;
    boost::signals2::connection setEndDragCallback( const enddrag_signal_t::slot_type& cb ) { return mEndDragSignal.connect(cb); }
""")
    D.rep("""private:
    ESource mSource = SOURCE_AGENT;
""", """private:
    enddrag_signal_t mEndDragSignal;
    ESource mSource = SOURCE_AGENT;
""")
    D.save()

# ---- the callers Firestorm has, restored (rlvui.cpp)
R = FixFile(LIB + "port/rlvui.cpp")
if "// CF-PORT-NEXT(UI): #include \"llnavigationbar.h\"" in R.s:
    R.rep('// CF-PORT-NEXT(UI): #include "llnavigationbar.h" // Navigation bar', '#include "llnavigationbar.h"            // Navigation bar')
    R.rep('// CF-PORT-NEXT(UI): #include "llteleporthistory.h"', '#include "llteleporthistory.h"')
    R.rep("""    // CF-PORT-NEXT(UI): the navigation bar's location control (LLNavigationBar::refreshLocationCtrl())
""", """    if (LLNavigationBar::instanceExists())
        LLNavigationBar::instance().refreshLocationCtrl();
""")
    R.rep("""        // CF-PORT-NEXT(UI): the teleport history (LLTeleportHistory, LLTeleportHistoryStorage): the last persistent entry
        // removed when it is the current location, and the current location cleared
""", """        //
        // Manipulate the teleport history
        //

        // If the last entry in the persistent teleport history matches the current teleport history entry then we should remove it
        LLTeleportHistory* pTpHistory = LLTeleportHistory::getInstance();
        LLTeleportHistoryStorage* pTpHistoryStg = LLTeleportHistoryStorage::getInstance();
        if ( (pTpHistory) && (pTpHistory->getItems().size() > 0) && (pTpHistory->getCurrentItemIndex() >= 0) &&
             (pTpHistoryStg) && (pTpHistoryStg->getItems().size() > 0) )
        {
            const LLTeleportHistoryItem& tpItem = pTpHistory->getItems().back();
            const LLTeleportHistoryPersistentItem& tpItemStg = pTpHistoryStg->getItems().back();
            if (pTpHistoryStg->compareByTitleAndGlobalPos(tpItemStg, LLTeleportHistoryPersistentItem(tpItem.mTitle, tpItem.mGlobalPos)))
            {
                // TODO-RLVa: [RLVa-1.2.2] Is there a reason why LLTeleportHistoryStorage::removeItem() doesn't trigger history changed?
                pTpHistoryStg->removeItem(static_cast<S32>(pTpHistoryStg->getItems().size()) - 1);
                pTpHistoryStg->mHistoryChangedSignal(-1);
            }
        }

        // Clear the current location in the teleport history
        if (pTpHistory)
            pTpHistory->updateCurrentLocation(gAgent.getPositionGlobal());
""")
    R.rep("""        // CF-PORT-NEXT(UI): LLTeleportHistory::updateCurrentLocation()
""", """        LLTeleportHistory* pTpHistory = LLTeleportHistory::getInstance();
        if ( (pTpHistory) && (NULL != gAgent.getRegion()) )
            pTpHistory->updateCurrentLocation(gAgent.getPositionGlobal());
""")
    R.rep("""    // CF-PORT-NEXT(UI): the navigation bar's "home_btn" (LLNavigationBar)
""", """    // <FS:Zi> Make navigation bar part of the UI
    // LLButton* pNavBarHomeBtn = LLNavigationBar::getInstance()->findChild<LLButton>("home_btn");
    LLButton* pNavBarHomeBtn = LLNavigationBar::instance().getView()->findChild<LLButton>("home_btn");
    // </FS:Zi>
    RLV_ASSERT(pNavBarHomeBtn);
    if (pNavBarHomeBtn)
        pNavBarHomeBtn->setEnabled(!(gRlvHandler.hasBehaviour(RLV_BHVR_TPLM) && gRlvHandler.hasBehaviour(RLV_BHVR_TPLOC)));
""")
    R.save()

print("navbar port done")
