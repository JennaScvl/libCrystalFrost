"""Re-runnable: copy Firestorm's llstatusbar.cpp/.h into port/ and apply the marked cuts."""
import sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile
from portlib import FS, LIB, read, write

have = set(open(SP + '/have_h.txt').read().split())
for name in ("llstatusbar.cpp", "llstatusbar.h"):
    write(LIB + "port/" + name, read(FS + name))

H = FixFile(LIB + "port/llstatusbar.h")
H.cut_includes(have, "STATUSBAR")
H.save()

C = FixFile(LIB + "port/llstatusbar.cpp")
C.cut_includes(have, "STATUSBAR")
C.rep("* @file llstatusbar.cpp\n", "* @file llstatusbar.cpp\n* libcrystalfrost: Firestorm's status bar, verbatim but for the marked cuts (CF-PORT-NEXT / CF-CUT).\n", 1)
C.rep('#include "llstatusbar.h"\n', '#include "llstatusbar.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n', 1)
C.rep('// CF-PORT-NEXT(STATUSBAR): #include "llaudioengine.h"', '// CF-CUT(AUDIO): #include "llaudioengine.h"') if '// CF-PORT-NEXT(STATUSBAR): #include "llaudioengine.h"' in C.s else C.cut_line('#include "llaudioengine.h"', 'AUDIO')

# ---- postBuild
C.cut_line('LLHints::getInstance()->registerHintTarget("linden_balance"', "UI")
C.comment_out("    r.set( x-SIM_STAT_WIDTH, y+MENU_BAR_HEIGHT-1, x, y+1);\n    LLStatGraph::Params sgp;",
              "    addChild(mSGPacketLoss);", "STATS",
              "the bandwidth and packet loss graphs (LLStatViewer's recordings are not ported)")
C.comment_out("    mPanelPresetsCameraPulldown = new LLPanelPresetsCameraPulldown();",
              "    mPanelNearByMedia->setVisible(false);", "STATUSBAR",
              "the camera presets, graphics presets, volume and nearby media pulldowns are not ported")
C.cut_line("mScriptOut->setMouseDownCallback(boost::bind(&LLFloaterScriptDebug::show, LLUUID::null));", "UI")
C.cut_line("mNearbyIcons = LLHUDIcon::scriptIconsNearby();", "HUDICONS", 2)

# ---- refresh
C.comment_out("        F32 bwtotal = gViewerThrottle.getMaxBandwidth() / 1000.f;", "        mSGBandwidth->setMax(bwtotal*1.25f);",
              "STATS", "the bandwidth graph's range (gViewerThrottle)")
C.comment_out("        const auto fps = LLTrace::get_frame_recording().getPeriodMedianPerSec(LLStatViewer::FPS);",
              '        mFPSText->setText(llformat("%.1f", fps));', "STATS",
              "the frame rate (LLStatViewer::FPS is not recorded; the library's frame is not the renderer's)")
C.comment_out("    LLMenuOptionPathfindingRebakeNavmesh& navmesh = LLMenuOptionPathfindingRebakeNavmesh::instance();",
              "        updateParcelIcons();\n    }\n    // </FS:Zi>", "PATHFINDING", "the navmesh rebake indicator")
C.comment_out("    bool mute_audio = LLAppViewer::instance()->getMasterSystemAudioMute();",
              "    mStreamToggle->setValue(!media_inst->isParcelAudioPlaying());", "MEDIA",
              "the volume, media and stream buttons' state (audio and media are not ported)")
C.comment_out("    if (mNearbyIcons != LLHUDIcon::scriptIconsNearby())", "        updateParcelIcons();\n    }", "HUDICONS",
              "script error icons nearby")

# ---- handlers
C.cut_line("LLFirstUse::receiveLindens();", "UI")
C.stub("void LLStatusBar::onClickBuyCurrency()", "BUY", None, "Status bar: buy currency")
C.stub("void LLStatusBar::onClickShop()", "marketplace", None, "Status bar: shop")

# ---- refresh: the rest of the frame rate block
C.comment_out("        auto fps_color{ fps_uncapped_color };", "            current_fps_color = fps_color;\n        }", "STATS",
              "the frame rate's colour (needs the frame rate)")

# ---- the pulldowns, master volume, media and stream toggles
for sig in ("void LLStatusBar::onMouseEnterPresetsCamera()", "void LLStatusBar::onMouseEnterPresets()",
            "void LLStatusBar::onMouseEnterVolume()", "void LLStatusBar::onMouseEnterNearbyMedia()"):
    C.stub(sig, "STATUSBAR", None, None, "the pulldown panels are not ported")
C.stub("void LLStatusBar::onClickVolume(void* data)", "AUDIO", None, "Status bar: master volume mute")
C.stub("void LLStatusBar::toggleMedia(bool enable)", "MEDIA", None, "Status bar: media toggle")
C.stub("void LLStatusBar::toggleStream(bool enable)", "MEDIA", None, "Status bar: stream toggle")

C.stub("void LLStatusBar::onClickStreamToggle(void* data)", "AUDIO", None, "Status bar: stream toggle")
C.rep("""        LLMenuOptionPathfindingRebakeNavmesh& navmesh = LLMenuOptionPathfindingRebakeNavmesh::instance();
        bool pathfinding_navmesh_dirty = navmesh.isRebakeNeeded();
        F32 pathfinding_dirty_icon_alpha = 1.0f;
        if (navmesh.isRebaking())""", """        // CF-PORT-NEXT(PATHFINDING): the navmesh rebake state (LLMenuOptionPathfindingRebakeNavmesh): never dirty here
        bool pathfinding_navmesh_dirty = false;
        F32 pathfinding_dirty_icon_alpha = 1.0f;
        if (false)  // CF-PORT-NEXT(PATHFINDING): navmesh.isRebaking()""")
C.rep('#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n',
      '#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n'
      '#include "lliconctrl.h"    // libcrystalfrost: Firestorm gets it through a header that is not ported\n', 1)
C.cut_line("mScriptOut->setVisible(LLHUDIcon::scriptIconsNearby());", "HUDICONS")
C.rep("            LLViewerInventoryItem* landmark = LLLandmarkActions::findLandmarkForAgentPos();",
      "            LLViewerInventoryItem* landmark = NULL; // CF-PORT-NEXT(LANDMARKS): LLLandmarkActions::findLandmarkForAgentPos()")
C.stub("bool LLStatusBar::rebakeRegionCallback(const LLSD& notification, const LLSD& response)", "PATHFINDING", "false", None,
       "the navmesh rebake (LLMenuOptionPathfindingRebakeNavmesh) is not ported")
C.comment_out("class LLBalanceHandler : public LLCommandHandler", "LLBalanceHandler gBalanceHandler;", "SLURL",
              "the secondlife:///app/balance/request command handler (LLCommandHandler dispatch is not ported)")
C.save()
print("ok")
