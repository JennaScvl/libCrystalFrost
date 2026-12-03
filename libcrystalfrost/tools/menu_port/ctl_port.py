"""Re-runnable: Firestorm's llviewercontrol.cpp/.h into port/ (the settings listeners), include cuts, hand cuts
(ctl_cuts.py), then the auto stubs listed in ctl_autostub.txt (file_autostub.py fills it from compile errors)."""
import os, shutil, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile, auto_stub_function
from portlib import FS, LIB, read, write

OLD = "M:/Projects/libCrystalFrost_step5_removed/llviewercontrol_seam/"
if os.path.exists(LIB + "port/seams/llviewercontrol.h"):
    os.makedirs(OLD, exist_ok=True)
    shutil.move(LIB + "port/seams/llviewercontrol.h", OLD + "llviewercontrol.h")
have = set(open(SP + "/have_h.txt").read().split()) | {"llviewercontrol.h"}
for n in ("llviewercontrol.cpp", "llviewercontrol.h"):
    write(LIB + "port/" + n, read(FS + n))
C = FixFile(LIB + "port/llviewercontrol.cpp")
C.cut_includes(have, "SETTINGS")
C.rep('#include "llviewercontrol.h"\n',
      '#include "llviewercontrol.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n', 1)
C.rep('''LLControlGroup gSavedSettings("Global");    // saved at end of session
LLControlGroup gSavedPerAccountSettings("PerAccount"); // saved at end of session
''', '''// libcrystalfrost: gSavedSettings, gSavedPerAccountSettings and gWarningSettings are port/cf_settings.cpp's (it loads them)
// LLControlGroup gSavedSettings("Global");    // saved at end of session
// LLControlGroup gSavedPerAccountSettings("PerAccount"); // saved at end of session
''')
C.rep('''LLControlGroup gWarningSettings("Warnings"); // persists ignored dialogs/warnings

std::string gLastRunVersion;
''', '''// LLControlGroup gWarningSettings("Warnings"); // persists ignored dialogs/warnings

// libcrystalfrost: gLastRunVersion is port/seams/llappviewer.cpp's
// std::string gLastRunVersion;
''')
if os.path.exists(SP + "/ctl_cuts.py"):
    exec(open(SP + "/ctl_cuts.py").read())
try:
    autos = [l.strip() for l in open(SP + "/ctl_autostub.txt") if l.strip()]
except FileNotFoundError:
    autos = []
for sym in autos:
    auto_stub_function(C, sym, "SETTINGS", None)
C.save()
c = FixFile(LIB + "CMakeLists.txt")
if "port/llviewercontrol.cpp" not in c.s:
    c.rep("    port/llfloaterpreference.cpp\n", "    port/llfloaterpreference.cpp\n    port/llviewercontrol.cpp\n")
c.save()
print("ok", len(autos), "auto stubs")
