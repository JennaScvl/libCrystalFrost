"""Port Firestorm's llmoveview (the Move floater and the stand / stop-flying panel) and lljoystickbutton."""
import os, shutil, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile
from portlib import FS, LIB, read, write, func

OLD = "M:/Projects/libCrystalFrost_step5_removed/moveview_seam/"
os.makedirs(OLD, exist_ok=True)
if os.path.exists(LIB + "port/seams/llmoveview.h"):
    shutil.move(LIB + "port/seams/llmoveview.h", OLD + "llmoveview.h")
for n in ("llmoveview.cpp", "llmoveview.h", "lljoystickbutton.cpp", "lljoystickbutton.h"):
    write(LIB + "port/" + n, read(FS + n))

have = set(open(SP + "/have_h.txt").read().split()) | {"llmoveview.h", "lljoystickbutton.h"}
m = FixFile(LIB + "port/llmoveview.cpp")
m.cut_includes(have, "UI")
m.cut_line('LLHints::getInstance()->registerHintTarget("stand_btn", mStandButton->getHandle());', "UI")
m.save()
j = FixFile(LIB + "port/lljoystickbutton.cpp")
j.cut_includes(have, "UI")
j.save()

c = FixFile(LIB + "CMakeLists.txt")
if "port/llmoveview.cpp" not in c.s:
    c.rep("    port/lltoolpie.cpp\n", "    port/lltoolpie.cpp\n    port/llmoveview.cpp\n    port/lljoystickbutton.cpp\n")
c.save()

# ---- the callers Firestorm has, restored
cf_av = read(FS + "llvoavatar.cpp")
a = FixFile(LIB + "port/llvoavatar.cpp")
a.rep("        // CF-CUT(UI): Update Movement Controls according to own Sitting mode (LLFloaterMove::setSittingMode)\n",
      "        // Update Movement Controls according to own Sitting mode\n        LLFloaterMove::setSittingMode(bSitting);\n")
if '#include "llmoveview.h"' not in a.s:
    a.rep('#include "llvoavatar.h"\n', '#include "llvoavatar.h"\n#include "llmoveview.h"\n', 1)
a.save()

r = FixFile(LIB + "port/rlvui.cpp")
r.rep("    // CF-PORT-NEXT(UI): LLFloaterMove::sUpdateMovementStatus(); (the movement floater)\n",
      "    LLFloaterMove::sUpdateMovementStatus();\n")
r.rep("""void RlvUIEnabler::onToggleUnsit()
{
    // CF-PORT-NEXT(UI): the stand/stop flying panel's "stand_btn" enabled while !@unsit (LLPanelStandStopFlying)
}""", func(read(FS + "rlvui.cpp"), "void RlvUIEnabler::onToggleUnsit()"))
if '#include "llmoveview.h"' not in r.s:
    r.rep('#include "rlvui.h"\n', '#include "rlvui.h"\n#include "llmoveview.h"\n', 1)
r.save()

g = FixFile(LIB + "port/seams/llagent.cpp")
g.rep("    // CF-CUT(UI): the movement floater's buttons (LLFloaterMove, \"moveview\") follow the movement keys\n", """    LLFloaterMove *floater_move = LLFloaterReg::findTypedInstance<LLFloaterMove>("moveview");
    if (floater_move)
    {
        floater_move->mForwardButton   ->setToggleState( gAgentCamera.getAtKey() > 0 || gAgentCamera.getWalkKey() > 0 );
        floater_move->mBackwardButton  ->setToggleState( gAgentCamera.getAtKey() < 0 || gAgentCamera.getWalkKey() < 0 );
        floater_move->mTurnLeftButton  ->setToggleState( gAgentCamera.getYawKey() > 0.f );
        floater_move->mTurnRightButton ->setToggleState( gAgentCamera.getYawKey() < 0.f );
        floater_move->mSlideLeftButton  ->setToggleState( gAgentCamera.getLeftKey() > 0.f );
        floater_move->mSlideRightButton ->setToggleState( gAgentCamera.getLeftKey() < 0.f );
        floater_move->mMoveUpButton    ->setToggleState( gAgentCamera.getUpKey() > 0 );
        floater_move->mMoveDownButton  ->setToggleState( gAgentCamera.getUpKey() < 0 );
    }
""")
g.rep("""    if (changed)
    {
        mRegionChangedSignal();
    }""", """    if (changed)
    {
        mRegionChangedSignal();
        // llagent.cpp setRegion(), verbatim
//      LLFloaterMove::sUpdateFlyingStatus();
// [RLVa:KB] - Checked: 2011-05-27 (RLVa-1.4.0a) | Added: RLVa-1.4.0a
        LLFloaterMove::sUpdateMovementStatus();
// [/RLVa:KB]
    }""")
for inc in ('#include "llmoveview.h"', '#include "llfloaterreg.h"'):
    if inc not in g.s:
        g.rep('#include "llagent.h"\n', '#include "llagent.h"\n' + inc + '\n', 1)
g.save()

# ---- the floater registration and the panel's place (llviewerfloaterreg.cpp, llviewerwindow.cpp initWorldUI)
u = FixFile(LIB + "client/cf_ui.cpp")
u.rep("""                LLFloaterReg::add("mini_map", "floater_map.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterMap>);""",
      """                LLFloaterReg::add("mini_map", "floater_map.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterMap>);
                LLFloaterReg::add("moveview", "floater_moveview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterMove>);""")
u.rep("            // CF-PORT-NEXT(UI): gHUDView, the stand/stop-flying panel, the pathfinding rebake button\n",
      """            // CF-PORT-NEXT(UI): gHUDView
            LLPanel* panel_ssf_container = gToolBarView->getChild<LLPanel>("state_management_buttons_container");

            LLPanelStandStopFlying* panel_stand_stop_flying = LLPanelStandStopFlying::getInstance();
            panel_ssf_container->addChild(panel_stand_stop_flying);

            // <FS:Ansariel> Leave this out for now until somebody wants to adjust the panel_toolbar_view.xml files...
            //LLPanelHideBeacon* panel_hide_beacon = LLPanelHideBeacon::getInstance();
            //panel_ssf_container->addChild(panel_hide_beacon);

            panel_ssf_container->setVisible(true);

            // CF-PORT-NEXT(UI): the pathfinding rebake button
""")
if '#include "llmoveview.h"' not in u.s:
    u.rep('#include "llviewermenu.h"\n', '#include "llviewermenu.h"\n#include "llmoveview.h"\n', 1)
u.save()
print("ok")
